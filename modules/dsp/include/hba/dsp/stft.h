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

namespace fft_detail {

using Four = float __attribute__((vector_size(16)));

[[gnu::always_inline]] inline Four load(const float* p) noexcept HBA_NONBLOCKING {
    Four v;
    __builtin_memcpy(&v, p, sizeof(v));
    return v;
}

[[gnu::always_inline]] inline void store(float* p, Four v) noexcept HBA_NONBLOCKING {
    __builtin_memcpy(p, &v, sizeof(v));
}

// Element `lane` of a, b, c and d at p + stride * lane.
template <typename At>
[[gnu::always_inline]] inline void storeTransposed(Four a, Four b, Four c, Four d, At&& at) noexcept HBA_NONBLOCKING {
    const Four ab0 = __builtin_shufflevector(a, b, 0, 4, 1, 5);
    const Four ab2 = __builtin_shufflevector(a, b, 2, 6, 3, 7);
    const Four cd0 = __builtin_shufflevector(c, d, 0, 4, 1, 5);
    const Four cd2 = __builtin_shufflevector(c, d, 2, 6, 3, 7);
    store(at(0), __builtin_shufflevector(ab0, cd0, 0, 1, 4, 5));
    store(at(1), __builtin_shufflevector(ab0, cd0, 2, 3, 6, 7));
    store(at(2), __builtin_shufflevector(ab2, cd2, 0, 1, 4, 5));
    store(at(3), __builtin_shufflevector(ab2, cd2, 2, 3, 6, 7));
}

} // namespace fft_detail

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
            for (int first = 0; first < n / 8; first += 4)
                gatherGroups<false>(
                    first, scratchRe, scratchIm, [&](int at) noexcept { return fft_detail::load(timeL + at); },
                    [&](int at) noexcept { return fft_detail::load(timeR + at); });
            transformFromStage16<false>(scratchRe, scratchIm, n);
        }
        unpackStereo(scratchRe, scratchIm, reL, imL, reR, imR);
    }

    // The same forward transform in two steps, for a frame whose samples are still coming in. Its first three stages
    // are size() / 8 groups of eight samples size() / 8 apart, so group g is whole once sample g + 7 * size() / 8 is
    // in: forwardGroups does groups [first, first + 4), first a multiple of 4, of the frame that starts at `start` in
    // two rings of size() samples, windowed, and forwardFinish the rest once every group is done.
    // `start` is a multiple of size() / 4. The two together play forwardStereo's bits.
    void forwardGroups(int first, const float* ringL, const float* ringR, int start, const float* window,
                       float* __restrict scratchRe, float* __restrict scratchIm) const noexcept HBA_NONBLOCKING {
        const int mask = size_ - 1;
        gatherGroups<false>(
            first, scratchRe, scratchIm,
            [&](int at) noexcept { return fft_detail::load(ringL + ((start + at) & mask)) * fft_detail::load(window + at); },
            [&](int at) noexcept { return fft_detail::load(ringR + ((start + at) & mask)) * fft_detail::load(window + at); });
    }

    void forwardFinish(float* scratchRe, float* scratchIm, float* reL, float* imL, float* reR,
                       float* imR) const noexcept HBA_NONBLOCKING {
        transformFromStage16<false>(scratchRe, scratchIm, size_);
        unpackStereo(scratchRe, scratchIm, reL, imL, reR, imR);
    }

  private:
    void unpackStereo(const float* __restrict scratchRe, const float* __restrict scratchIm, float* __restrict reL,
                      float* __restrict imL, float* __restrict reR, float* __restrict imR) const noexcept HBA_NONBLOCKING {
        const int n = size_;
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

        const float* __restrict mirrorRe = scratchRe + half;
        const float* __restrict mirrorIm = scratchIm + half;
        for (int k = 1; k < half; ++k) {
            const float zr1 = scratchRe[k];
            const float zi1 = scratchIm[k];
            const float zr2 = mirrorRe[half - k];
            const float zi2 = mirrorIm[half - k];

            reL[k] = 0.5f * (zr1 + zr2);
            imL[k] = 0.5f * (zi1 - zi2);
            reR[k] = 0.5f * (zi1 + zi2);
            imR[k] = 0.5f * (zr2 - zr1);
        }
    }

  public:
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
        gatherInverse(reL, imL, reR, imR, [](fft_detail::Four v, int) noexcept { return v; }, timeL, timeR);
        transformFromStage16<true>(timeL, timeR, n);
    }

    // The inverse of the spectrum with bin k multiplied by gain[k]: one pass over the bins for the gain and the
    // transform's first stages. The outputs are apart from every input.
    void inverseStereo(const float* reL, const float* imL, const float* reR, const float* imR, const float* gain,
                       float* timeL, float* timeR) const noexcept HBA_NONBLOCKING {
        gatherInverse(
            reL, imL, reR, imR, [gain](fft_detail::Four v, int k) noexcept { return v * fft_detail::load(gain + k); },
            timeL, timeR);
        transformFromStage16<true>(timeL, timeR, size_);
    }

  private:
    // Stages 2, 4 and 8 of the inverse of a stereo half-spectrum, whose four bins from k on `scaled(v, k)` scales.
    template <typename Scaled>
    void gatherInverse(const float* __restrict reL, const float* __restrict imL, const float* __restrict reR,
                       const float* __restrict imR, Scaled&& scaled, float* __restrict timeL,
                       float* __restrict timeR) const noexcept HBA_NONBLOCKING {
        using namespace fft_detail;
        const int n = size_;
        const int half = n / 2;
        const int eighth = n / 8;
        const auto bins = [&](const float* from, int k) noexcept { return scaled(load(from + k), k); };
        const auto reversed = [](Four v) noexcept { return __builtin_shufflevector(v, v, 3, 2, 1, 0); };
        // Z = L + jR at bins at .. at + 3: the spectrum itself below Nyquist, its conjugate's mirror above.
        const auto packedRe = [&](int at) noexcept {
            const int k = at < half ? at : n - at - 3;
            const Four l = bins(reL, k);
            const Four r = bins(imR, k);
            return at < half ? l - r : reversed(l + r);
        };
        const auto packedIm = [&](int at) noexcept {
            const int k = at < half ? at : n - at - 3;
            const Four l = bins(imL, k);
            const Four r = bins(reR, k);
            return at < half ? l + r : reversed(r - l);
        };
        // The first four groups hold DC and Nyquist, which are real: their imaginary parts are left out.
        std::array<float, 32> firstRe, firstIm;
        for (int j = 0; j < 8; ++j) {
            for (int g = 0; g < 4; ++g) {
                const int at = j * eighth + g;
                const int k = at <= half ? at : n - at;
                const auto bin = [&](const float* from) noexcept { return scaled(Four{from[k]}, k)[0]; };
                const auto to = static_cast<std::size_t>(4 * j + g);
                if (at == 0 || at == half) {
                    firstRe[to] = bin(reL);
                    firstIm[to] = bin(reR);
                } else {
                    firstRe[to] = at < half ? bin(reL) - bin(imR) : bin(reL) + bin(imR);
                    firstIm[to] = at < half ? bin(imL) + bin(reR) : bin(reR) - bin(imL);
                }
            }
        }
        const auto firstAt = [&](const std::array<float, 32>& from, int at) noexcept {
            return load(&from[static_cast<std::size_t>(at / eighth * 4)]);
        };
        gatherGroups<true>(
            0, timeL, timeR, [&](int at) noexcept { return firstAt(firstRe, at); },
            [&](int at) noexcept { return firstAt(firstIm, at); });
        for (int first = 4; first < eighth; first += 4)
            gatherGroups<true>(first, timeL, timeR, packedRe, packedIm);
    }

    // Stages 2, 4 and 8 of one group (V = float) or of four side by side (V = Four), in place.
    template <bool Inverse, typename V>
    [[gnu::always_inline]] void stages248Block(V* __restrict r, V* __restrict i) const noexcept HBA_NONBLOCKING {
        const float wr4_1 = twiddleRe_[3];
        const float wi4_1 = Inverse ? -twiddleIm_[3] : twiddleIm_[3];
        const float wr8_1 = twiddleRe_[5];
        const float wi8_1 = Inverse ? -twiddleIm_[5] : twiddleIm_[5];
        const float wr8_2 = twiddleRe_[6];
        const float wi8_2 = Inverse ? -twiddleIm_[6] : twiddleIm_[6];
        const float wr8_3 = twiddleRe_[7];
        const float wi8_3 = Inverse ? -twiddleIm_[7] : twiddleIm_[7];

        // Stage 2 (wr = 1, wi = 0)
        const V a0r = r[0] + r[1], a0i = i[0] + i[1];
        const V a1r = r[0] - r[1], a1i = i[0] - i[1];
        const V a2r = r[2] + r[3], a2i = i[2] + i[3];
        const V a3r = r[2] - r[3], a3i = i[2] - i[3];
        const V a4r = r[4] + r[5], a4i = i[4] + i[5];
        const V a5r = r[4] - r[5], a5i = i[4] - i[5];
        const V a6r = r[6] + r[7], a6i = i[6] + i[7];
        const V a7r = r[6] - r[7], a7i = i[6] - i[7];

        // Stage 4
        const V b0r = a0r + a2r, b0i = a0i + a2i;
        const V b2r = a0r - a2r, b2i = a0i - a2i;
        const V t3r = wr4_1 * a3r - wi4_1 * a3i;
        const V t3i = wr4_1 * a3i + wi4_1 * a3r;
        const V b1r = a1r + t3r, b1i = a1i + t3i;
        const V b3r = a1r - t3r, b3i = a1i - t3i;

        const V b4r = a4r + a6r, b4i = a4i + a6i;
        const V b6r = a4r - a6r, b6i = a4i - a6i;
        const V t7r = wr4_1 * a7r - wi4_1 * a7i;
        const V t7i = wr4_1 * a7i + wi4_1 * a7r;
        const V b5r = a5r + t7r, b5i = a5i + t7i;
        const V b7r = a5r - t7r, b7i = a5i - t7i;

        // Stage 8
        r[0] = b0r + b4r;
        i[0] = b0i + b4i;
        r[4] = b0r - b4r;
        i[4] = b0i - b4i;
        const V u5r = wr8_1 * b5r - wi8_1 * b5i;
        const V u5i = wr8_1 * b5i + wi8_1 * b5r;
        r[1] = b1r + u5r;
        i[1] = b1i + u5i;
        r[5] = b1r - u5r;
        i[5] = b1i - u5i;
        const V u6r = wr8_2 * b6r - wi8_2 * b6i;
        const V u6i = wr8_2 * b6i + wi8_2 * b6r;
        r[2] = b2r + u6r;
        i[2] = b2i + u6i;
        r[6] = b2r - u6r;
        i[6] = b2i - u6i;
        const V u7r = wr8_3 * b7r - wi8_3 * b7i;
        const V u7i = wr8_3 * b7i + wi8_3 * b7r;
        r[3] = b3r + u7r;
        i[3] = b3i + u7i;
        r[7] = b3r - u7r;
        i[7] = b3i - u7i;
    }

    template <bool Inverse>
    void stages248InPlace(float* __restrict re, float* __restrict im, int n) const noexcept HBA_NONBLOCKING {
        for (int start = 0; start < n; start += 8) {
            stages248Block<Inverse>(re + start, im + start);
        }
    }

    // Stages 2, 4 and 8 of groups [first, first + 4), read from natural order through `re(at)` and `im(at)`, which
    // give samples at .. at + 3, and written where bit reversal puts them.
    template <bool Inverse, typename Re, typename Im>
    [[gnu::always_inline]] void gatherGroups(int first, float* __restrict dstRe, float* __restrict dstIm, Re&& re,
                                             Im&& im) const noexcept HBA_NONBLOCKING {
        const int eighth = size_ / 8;
        fft_detail::Four r[8] = {re(first),
                                 re(first + 4 * eighth),
                                 re(first + 2 * eighth),
                                 re(first + 6 * eighth),
                                 re(first + eighth),
                                 re(first + 5 * eighth),
                                 re(first + 3 * eighth),
                                 re(first + 7 * eighth)};
        fft_detail::Four i[8] = {im(first),
                                 im(first + 4 * eighth),
                                 im(first + 2 * eighth),
                                 im(first + 6 * eighth),
                                 im(first + eighth),
                                 im(first + 5 * eighth),
                                 im(first + 3 * eighth),
                                 im(first + 7 * eighth)};
        stages248Block<Inverse>(r, i);
        const auto* rev = bitRev_.data() + first;
        fft_detail::storeTransposed(r[0], r[1], r[2], r[3], [&](int g) noexcept { return dstRe + rev[g]; });
        fft_detail::storeTransposed(r[4], r[5], r[6], r[7], [&](int g) noexcept { return dstRe + rev[g] + 4; });
        fft_detail::storeTransposed(i[0], i[1], i[2], i[3], [&](int g) noexcept { return dstIm + rev[g]; });
        fft_detail::storeTransposed(i[4], i[5], i[6], i[7], [&](int g) noexcept { return dstIm + rev[g] + 4; });
    }

    // The stage of butterflies `half` apart.
    template <bool Inverse>
    void stage(float* __restrict re, float* __restrict im, int n, int half) const noexcept HBA_NONBLOCKING {
        using namespace fft_detail;
        const float* twRe = twiddleRe_.data() + half;
        const float* twIm = twiddleIm_.data() + half;
        for (int start = 0; start < n; start += 2 * half) {
            float* evenRe = re + start;
            float* evenIm = im + start;
            for (int k = 0; k < half; k += 4) {
                const Four wr = load(twRe + k);
                const Four wi = Inverse ? -load(twIm + k) : load(twIm + k);
                const Four orVal = load(evenRe + half + k);
                const Four oiVal = load(evenIm + half + k);
                const Four tr = wr * orVal - wi * oiVal;
                const Four ti = wr * oiVal + wi * orVal;
                const Four er = load(evenRe + k);
                const Four ei = load(evenIm + k);
                store(evenRe + half + k, er - tr);
                store(evenIm + half + k, ei - ti);
                store(evenRe + k, er + tr);
                store(evenIm + k, ei + ti);
            }
        }
    }

    // The stages of butterflies `half` and 2 * `half` apart in one pass over the data, scaled when they are an
    // inverse transform's last.
    template <bool Inverse, bool Scaled>
    void stagePair(float* __restrict re, float* __restrict im, int n, int half) const noexcept HBA_NONBLOCKING {
        using namespace fft_detail;
        const float* tw1Re = twiddleRe_.data() + half;
        const float* tw1Im = twiddleIm_.data() + half;
        const float* tw2Re = twiddleRe_.data() + 2 * half;
        const float* tw2Im = twiddleIm_.data() + 2 * half;
        const auto put = [&](float* p, Four v) noexcept {
            if constexpr (Scaled)
                store(p, v * invSize_);
            else
                store(p, v);
        };
        for (int start = 0; start < n; start += 4 * half) {
            float* r = re + start;
            float* i = im + start;
            for (int k = 0; k < half; k += 4) {
                const Four wr = load(tw1Re + k);
                const Four wi = Inverse ? -load(tw1Im + k) : load(tw1Im + k);
                const Four x1r = load(r + half + k), x1i = load(i + half + k);
                const Four x3r = load(r + 3 * half + k), x3i = load(i + 3 * half + k);
                const Four t1r = wr * x1r - wi * x1i;
                const Four t1i = wr * x1i + wi * x1r;
                const Four t3r = wr * x3r - wi * x3i;
                const Four t3i = wr * x3i + wi * x3r;
                const Four x0r = load(r + k), x0i = load(i + k);
                const Four x2r = load(r + 2 * half + k), x2i = load(i + 2 * half + k);
                const Four a0r = x0r + t1r, a0i = x0i + t1i;
                const Four a1r = x0r - t1r, a1i = x0i - t1i;
                const Four a2r = x2r + t3r, a2i = x2i + t3i;
                const Four a3r = x2r - t3r, a3i = x2i - t3i;
                const Four ur = load(tw2Re + k);
                const Four ui = Inverse ? -load(tw2Im + k) : load(tw2Im + k);
                const Four vr = load(tw2Re + half + k);
                const Four vi = Inverse ? -load(tw2Im + half + k) : load(tw2Im + half + k);
                const Four b2r = ur * a2r - ui * a2i;
                const Four b2i = ur * a2i + ui * a2r;
                const Four b3r = vr * a3r - vi * a3i;
                const Four b3i = vr * a3i + vi * a3r;
                put(r + k, a0r + b2r);
                put(i + k, a0i + b2i);
                put(r + 2 * half + k, a0r - b2r);
                put(i + 2 * half + k, a0i - b2i);
                put(r + half + k, a1r + b3r);
                put(i + half + k, a1i + b3i);
                put(r + 3 * half + k, a1r - b3r);
                put(i + 3 * half + k, a1i - b3i);
            }
        }
    }

    template <bool Inverse>
    void transformFromStage16(float* __restrict re, float* __restrict im, int n) const noexcept HBA_NONBLOCKING {
        int half = 8;
        // An odd number of stages is left where n is an even power of two.
        if ((n & 0x15555) != 0) {
            stage<Inverse>(re, im, n, half);
            half *= 2;
        }
        for (; 4 * half < n; half *= 4)
            stagePair<Inverse, false>(re, im, n, half);
        stagePair<Inverse, Inverse>(re, im, n, half);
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

// The last size() samples of a stereo signal and, every quarter of that, their windowed spectrum.
//
// A frame's first output sample is due one sample after its last input sample, so what needs the whole spectrum is all
// worked out in the audio block where the frame falls due, and at 192 kHz a frame is a large part of a small block. The
// transform's first stages need only the samples they read: they are done while the hop's second half comes in, four
// groups every fourth sample, and the spectrum has the bits it has when they are done at the end.
template <int MaxN> class FrameAnalysis {
  public:
    void prepare(int size) noexcept HBA_NONBLOCKING {
        size_ = size;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto* ring : {&ringL_, &ringR_})
            for (int i = 0; i < size_; ++i)
                (*ring)[static_cast<std::size_t>(i)] = 0.0f;
        pos_ = 0;
        arrived_ = 0;
        grouped_ = 0;
    }

    // Where the next sample goes in a ring of size() samples: after a frame's last sample, where the frame starts.
    int position() const noexcept HBA_NONBLOCKING { return pos_; }

    // Takes a sample, silence for one that is not a number, and says whether it is a frame's last: spectrum() is due.
    // `ahead` is whether a spectrum is expected; without it spectrum() does the whole transform.
    bool push(const RealFft<MaxN>& fft, const float* window, float l, float r,
              bool ahead = true) noexcept HBA_NONBLOCKING {
        if (arrived_ == 0)
            grouped_ = 0;
        const auto p = static_cast<std::size_t>(pos_);
        ringL_[p] = std::isfinite(l) ? l : 0.0f;
        ringR_[p] = std::isfinite(r) ? r : 0.0f;
        pos_ = (pos_ + 1) & (size_ - 1);
        ++arrived_;
        const int hop = size_ / 4;
        if (ahead && (arrived_ & 3) == 0 && grouped_ + 4 <= arrived_ - hop / 2)
            group(fft, window, (pos_ + hop - arrived_) & (size_ - 1));
        if (arrived_ < hop)
            return false;
        arrived_ = 0;
        return true;
    }

    // The spectrum of the frame push() said was whole, before the next push().
    void spectrum(const RealFft<MaxN>& fft, const float* window, float* reL, float* imL, float* reR,
                  float* imR) noexcept HBA_NONBLOCKING {
        while (grouped_ < size_ / 8)
            group(fft, window, pos_);
        fft.forwardFinish(partRe_.data(), partIm_.data(), reL, imL, reR, imR);
    }

  private:
    void group(const RealFft<MaxN>& fft, const float* window, int start) noexcept HBA_NONBLOCKING {
        fft.forwardGroups(grouped_, ringL_.data(), ringR_.data(), start, window, partRe_.data(), partIm_.data());
        grouped_ += 4;
    }

    int size_ = MaxN;
    int pos_ = 0;
    int arrived_ = 0; // samples of the hop that are in
    int grouped_ = 0; // groups of its frame that are done
    std::array<float, MaxN> ringL_{};
    std::array<float, MaxN> ringR_{};
    std::array<float, MaxN> partRe_{};
    std::array<float, MaxN> partIm_{};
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
        main_.prepare(size_);
        side_.prepare(size_);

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
        main_.reset();
        side_.reset();
        for (auto& x : outL_)
            x = 0.0f;
        for (auto& x : outR_)
            x = 0.0f;
    }

    int fftSize() const noexcept HBA_NONBLOCKING { return size_; }
    int hopSize() const noexcept HBA_NONBLOCKING { return hop_; }
    int latencySamples() const noexcept HBA_NONBLOCKING { return size_; }

    // Processes one stereo sample (and optional stereo sidechain sample).
    // Invokes `processFrame(FrameBuffers&)` every `hopSize()` samples.
    template <typename FrameFn>
    void processSample(float inL, float inR, float scL, float scR, bool analyzeSidechain, float& outL, float& outR,
                       FrameFn&& processFrame) noexcept HBA_NONBLOCKING {
        const auto p = static_cast<std::size_t>(main_.position());
        outL = outL_[p];
        outR = outR_[p];
        outL_[p] = 0.0f;
        outR_[p] = 0.0f;

        side_.push(fft_, anaWin_.data(), scL, scR, analyzeSidechain);
        if (main_.push(fft_, anaWin_.data(), inL, inR)) [[unlikely]]
            runHop(analyzeSidechain, processFrame);
    }

  private:
    template <typename FrameFn>
#if defined(__clang__) || defined(__GNUC__)
    __attribute__((noinline))
#elif defined(_MSC_VER)
    __declspec(noinline)
#endif
    void runHop(bool analyzeSidechain, FrameFn&& processFrame) noexcept HBA_NONBLOCKING {
        main_.spectrum(fft_, anaWin_.data(), reL_.data(), imL_.data(), reR_.data(), imR_.data());
        if (analyzeSidechain)
            side_.spectrum(fft_, anaWin_.data(), scReL_.data(), scImL_.data(), scReR_.data(), scImR_.data());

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

    // Overlap-adds a stereo synthesis frame into the output ring where the frame starts, in two contiguous runs.
    void overlapAddRing(const float* __restrict srcL, const float* __restrict srcR, float* __restrict dstL,
                        float* __restrict dstR) const noexcept HBA_NONBLOCKING {
        const float* __restrict w = synWin_.data();
        const int pos = main_.position();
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
    RealFft<MaxN> fft_{};
    FrameAnalysis<MaxN> main_{};
    FrameAnalysis<MaxN> side_{};

    std::array<float, MaxN> anaWin_{};
    std::array<float, MaxN> synWin_{};
    std::array<float, MaxN> outL_{};
    std::array<float, MaxN> outR_{};

    std::array<float, MaxN> timeL_{};
    std::array<float, MaxN> timeR_{};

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
