// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sk/giant_fft.h"

#include <hba/dsp/limiter.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <numeric>
#include <span>

namespace sk {

namespace {

constexpr double kTwoPi = 6.283185307179586476925286766559;
constexpr double kPi = 3.1415926535897932384626433832795;

double wrapPi(double a) noexcept HBA_NONBLOCKING {
    constexpr double kInvTwoPi = 1.0 / kTwoPi;
    return a - kTwoPi * std::floor((a + kPi) * kInvTwoPi);
}

double wrapRange(double x, double period) noexcept HBA_NONBLOCKING {
    if (period <= 0.0)
        return 0.0;
    double r = std::fmod(x, period);
    if (r < 0.0)
        r += period;
    return r;
}

float tukeyWeight(int i, int n, float alpha) noexcept HBA_NONBLOCKING {
    if (alpha <= 1.0e-5f || n <= 1)
        return 1.0f;
    const float edge = 0.5f * std::clamp(alpha, 0.0f, 0.3f) * static_cast<float>(n - 1);
    if (edge < 1.0f)
        return 1.0f;
    const float fi = static_cast<float>(i);
    if (fi < edge)
        return 0.5f * (1.0f - std::cos(static_cast<float>(kPi) * fi / edge));
    const float rem = static_cast<float>(n - 1) - fi;
    if (rem < edge)
        return 0.5f * (1.0f - std::cos(static_cast<float>(kPi) * rem / edge));
    return 1.0f;
}

std::uint32_t nextU32(std::uint32_t& state) noexcept HBA_NONBLOCKING {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int nextPow2(int n) noexcept HBA_NONBLOCKING {
    int p = kMinGiantFftSize;
    while (p < n && p < kMaxGiantFftSize)
        p <<= 1;
    return p;
}

float circularDist(float a, float b, float period) noexcept HBA_NONBLOCKING {
    const float d = std::fabs(a - b);
    return std::min(d, std::max(0.0f, period - d));
}

float freqToLogNorm(float hz) noexcept HBA_NONBLOCKING {
    constexpr float kMin = 20.0f;
    constexpr float kMax = 20000.0f;
    const float clamped = std::clamp(hz, kMin, kMax);
    return std::log2(clamped / kMin) / std::log2(kMax / kMin);
}

} // namespace

void GiantFft::prepare(int maxSize) {
    maxSize_ = nextPow2(std::clamp(maxSize, kMinGiantFftSize, kMaxGiantFftSize));
    twiddleRe_.assign(static_cast<std::size_t>(maxSize_), 0.0f);
    twiddleIm_.assign(static_cast<std::size_t>(maxSize_), 0.0f);
    bitRev_.assign(static_cast<std::size_t>(maxSize_), 0u);
    const int n = maxSize_;
    const int bits = static_cast<int>(std::bit_width(static_cast<unsigned>(n))) - 1;
    const int half = n / 2;
    for (int i = 0; i < n; ++i) {
        std::uint32_t rev = 0;
        auto x = static_cast<std::uint32_t>(i);
        for (int b = 0; b < bits; ++b) {
            rev = (rev << 1u) | (x & 1u);
            x >>= 1u;
        }
        bitRev_[static_cast<std::size_t>(i)] = rev;
    }

    // Store contiguous stride-1 twiddle tables per stage at [halfLen, 2 * halfLen).
    for (int k = 0; k < half; ++k) {
        const double ang = -kTwoPi * static_cast<double>(k) / static_cast<double>(n);
        twiddleRe_[static_cast<std::size_t>(half + k)] = static_cast<float>(std::cos(ang));
        twiddleIm_[static_cast<std::size_t>(half + k)] = static_cast<float>(std::sin(ang));
    }
    for (int h = half >> 1; h >= 1; h >>= 1) {
        for (int k = 0; k < h; ++k) {
            twiddleRe_[static_cast<std::size_t>(h + k)] = twiddleRe_[static_cast<std::size_t>(2 * h + 2 * k)];
            twiddleIm_[static_cast<std::size_t>(h + k)] = twiddleIm_[static_cast<std::size_t>(2 * h + 2 * k)];
        }
    }

    configure(std::min(maxSize_, 16384));
}

void GiantFft::configure(int fftSize) noexcept HBA_NONBLOCKING {
    if (maxSize_ <= 0)
        return;
    size_ = nextPow2(std::clamp(fftSize, kMinGiantFftSize, maxSize_));
    stages_ = static_cast<int>(std::bit_width(static_cast<unsigned>(size_))) - 1;
    shift_ = static_cast<int>(std::bit_width(static_cast<unsigned>(maxSize_))) - 1 - stages_;
}

void GiantFft::transform(float* re, float* im, bool inverse) const noexcept HBA_NONBLOCKING {
    if (size_ <= 0)
        return;
    for (int pass = 0; pass < passes(); ++pass)
        range(re, im, inverse, pass, 0, pass == 0 ? size_ : size_ / 2);
}

void GiantFft::range(float* re, float* im, bool inverse, int pass, int first, int last) const noexcept HBA_NONBLOCKING {
    if (pass == 0) {
        for (int i = first; i < last; ++i) {
            const auto j = static_cast<int>(bitRev_[static_cast<std::size_t>(i)] >> shift_);
            if (i < j) {
                std::swap(re[i], re[j]);
                std::swap(im[i], im[j]);
            }
        }
        return;
    }
    const float sign = inverse ? -1.f : 1.f;
    const int half = 1 << (pass - 1);
    const auto twBase = static_cast<std::size_t>(half);
    const float scale = inverse && pass == stages_ ? 1.f / static_cast<float>(size_) : 1.f;
    for (int start = first; start < last;) {
        const int offset = start & (half - 1);
        const int base = (start - offset) * 2;
        const int end = std::min(half, offset + last - start);
        for (int k = offset; k < end; ++k) {
            const float wr = twiddleRe_[twBase + static_cast<std::size_t>(k)];
            const float wi = sign * twiddleIm_[twBase + static_cast<std::size_t>(k)];
            const int i0 = base + k;
            const int i1 = i0 + half;
            const float tr = wr * re[i1] - wi * im[i1];
            const float ti = wr * im[i1] + wi * re[i1];
            const float ur = re[i0];
            const float ui = im[i0];

            re[i0] = (ur + tr) * scale;
            im[i0] = (ui + ti) * scale;
            re[i1] = (ur - tr) * scale;
            im[i1] = (ui - ti) * scale;
        }
        start += end - offset;
    }
}

void GroupDelayTransformer::prepare(int maxFftSize) {
    fft_.prepare(maxFftSize);
    const auto n = static_cast<std::size_t>(fft_.maxSize());
    const auto bins = n / 2 + 1;
    re_.assign(n, 0.0f);
    im_.assign(n, 0.0f);
    mag_.assign(bins, 0.0f);
    smoothMag_.assign(bins, 0.0f);
    phase_.assign(bins, 0.0f);
    tau_.assign(bins, 0.0f);
    segOfBin_.assign(bins, 0u);
    segments_.resize(kMaxSegments);
    clusters_.resize(kMaxClusters);
    order_.resize(kMaxSegments);
    perm_.resize(kMaxClusters);
    slots_.resize(kMaxClusters);
    tailL_.assign(n, 0.0f);
    tailR_.assign(n, 0.0f);
}

int GroupDelayTransformer::chooseFftSize(int captureSamples, int padMode, int maxFftSize) noexcept HBA_NONBLOCKING {
    const int needed = padMode == static_cast<int>(PadMode::linear2x) ? captureSamples * 2 : captureSamples;
    return nextPow2(std::clamp(needed, kMinGiantFftSize, maxFftSize));
}

float subMask(float hz, float pivotHz) noexcept HBA_NONBLOCKING {
    if (pivotHz <= 20.5f)
        return 1.0f;
    if (hz <= pivotHz)
        return 0.0f;
    if (hz >= 2.0f * pivotHz)
        return 1.0f;
    return 0.5f * (1.0f - std::cos(static_cast<float>(kPi) * (hz / pivotHz - 1.0f)));
}

float previewWarpCurve(const std::array<float, kWarpPoints>& warp, float u) noexcept HBA_NONBLOCKING {
    const float clamped = std::clamp(u, 0.0f, 1.0f);
    const float pos = clamped * static_cast<float>(kWarpPoints - 1);
    const auto i0 = std::min(static_cast<std::size_t>(pos), static_cast<std::size_t>(kWarpPoints - 1));
    const auto i1 = std::min(i0 + 1, static_cast<std::size_t>(kWarpPoints - 1));
    const float frac = pos - static_cast<float>(i0);
    // Smooth cosine interpolation keeps drawn bends continuous without overshoot ringing.
    const float s = 0.5f * (1.0f - std::cos(static_cast<float>(kPi) * frac));
    return warp[i0] + (warp[i1] - warp[i0]) * s;
}

namespace {
struct DelayField {
    const TransformSettings& settings;
    double spread, shearBaseLog, invShearSpan, bouncePhase;
    bool hasWarp, active;

    DelayField(const TransformSettings& s, float sign) noexcept HBA_NONBLOCKING
        : settings(s),
          spread(0.08 * sign * s.stereoSpread),
          shearBaseLog(std::log2(std::max(40.0, static_cast<double>(s.subPivotHz)))),
          invShearSpan(1.0 / (std::log2(20000.0) - shearBaseLog)),
          bouncePhase(static_cast<double>(s.bouncePhaseDeg) * kPi / 180.0),
          hasWarp(std::any_of(s.warp.begin(), s.warp.end(), [](float w) { return std::fabs(w) >= 1.0e-6f; })),
          active(hasWarp || spread != 0.0 || s.shear != 0.0f || s.bounce != 0.0f) {}

    double fraction(double hz, double mask) const noexcept HBA_NONBLOCKING {
        if (!active || mask == 0.0)
            return 0.0;
        const double logHz = std::log2(std::max(20.0, hz));
        const double u = std::clamp((logHz - std::log2(20.0)) / std::log2(1000.0), 0.0, 1.0);
        const double shearU = std::clamp((logHz - shearBaseLog) * invShearSpan, 0.0, 1.0);
        double result = spread + settings.shear * (shearU - 0.25) * 0.4;
        if (hasWarp)
            result += 0.35 * previewWarpCurve(settings.warp, static_cast<float>(u));
        if (settings.bounce != 0.0f)
            result += 0.22 * settings.bounce * std::sin(kTwoPi * settings.bounceRate * u + bouncePhase);
        return mask * result;
    }
};
} // namespace

float delayFraction(const TransformSettings& settings, float hz, float stereoSign) noexcept HBA_NONBLOCKING {
    return static_cast<float>(DelayField(settings, stereoSign).fraction(hz, subMask(hz, settings.subPivotHz)));
}

void GroupDelayTransformer::measureGroupDelay(const float* input, int inputLen, int fftSize, float* outTauSamples,
                                              float* outMag) noexcept HBA_NONBLOCKING {
    fft_.configure(fftSize);
    const int n = fft_.size();
    const int half = n / 2;
    const int copyLen = std::clamp(inputLen, 0, n);
    for (int i = 0; i < copyLen; ++i) {
        re_[static_cast<std::size_t>(i)] = std::isfinite(input[i]) ? input[i] : 0.0f;
        im_[static_cast<std::size_t>(i)] = 0.0f;
    }
    for (int i = copyLen; i < n; ++i) {
        re_[static_cast<std::size_t>(i)] = 0.0f;
        im_[static_cast<std::size_t>(i)] = 0.0f;
    }
    fft_.transform(re_.data(), im_.data(), false);

    double prevPhase = std::atan2(static_cast<double>(im_[0]), static_cast<double>(re_[0]));
    outMag[0] = std::hypot(re_[0], im_[0]);
    outTauSamples[0] = 0.0f;
    const double nOverTwoPi = static_cast<double>(n) / kTwoPi;
    for (int k = 1; k <= half; ++k) {
        const auto uk = static_cast<std::size_t>(k);
        const double r = static_cast<double>(re_[uk]);
        const double im = static_cast<double>(im_[uk]);
        const double ph = std::atan2(im, r);
        const double dph = wrapPi(ph - prevPhase);
        prevPhase = ph;
        outMag[k] = static_cast<float>(std::hypot(r, im));
        outTauSamples[k] = static_cast<float>(wrapRange(-nOverTwoPi * dph, static_cast<double>(n)));
    }
}

// Count fixed ranges instead of timing the CPU. A host may issue the next block immediately.
// Trigonometric passes use smaller ranges than copies and butterflies.
namespace {
constexpr int kReverseSamples = 256;
constexpr int kMeasureBins = 128;
constexpr int kPhaseBins = 64;
constexpr int kButterflies = 4096;
// The first stages cross more groups per range and spend more time on indexing.
constexpr int kShortStages = 2;
constexpr int kShortButterflies = 1024;
struct Ranges {
    int copy, reverse, stage, shortStage, fft, measure, smooth, peaks, means, phase, channel, finish;
    explicit Ranges(int n, int passes) noexcept HBA_NONBLOCKING
        : copy((n + 2047) / 2048),
          reverse(n / kReverseSamples),
          stage((n / 2 + kButterflies - 1) / kButterflies),
          shortStage((n / 2 + kShortButterflies - 1) / kShortButterflies),
          fft(reverse + kShortStages * shortStage + (passes - 1 - kShortStages) * stage),
          measure(n / 2 / kMeasureBins),
          smooth(copy),
          peaks(n / 1024),
          means(n / 512),
          phase(n / 2 / kPhaseBins),
          channel(copy + fft + measure + smooth + peaks + means + 1 + phase + fft + copy),
          finish(n / 1024) {}
};
} // namespace

void GroupDelayTransformer::begin(const float* inL, const float* inR, float* outL, float* outR, int captureSamples,
                                  const TransformSettings& settings, FieldReport& report,
                                  bool wrapTail) noexcept HBA_NONBLOCKING {
    work_ = {};
    if (captureSamples <= 0 || fft_.maxSize() <= 0)
        return;
    const int n = chooseFftSize(captureSamples, settings.padMode, fft_.maxSize());
    fft_.configure(n);
    const Ranges ranges(n, fft_.passes());
    report = {};
    work_.inL = inL;
    work_.inR = inR;
    work_.outL = outL;
    work_.outR = outR;
    work_.cap = std::min(captureSamples, n);
    work_.report = &report;
    work_.settings = settings;
    work_.wrap = wrapTail;
    work_.total = 2 * ranges.channel + 3 * ranges.copy + ranges.finish;
}

void GroupDelayTransformer::advanceTo(int end) noexcept HBA_NONBLOCKING {
    const int last = std::min(work_.total, end);
    while (work_.done < last)
        slice(work_.done++);
}

void GroupDelayTransformer::process(const float* inL, const float* inR, float* outL, float* outR, int captureSamples,
                                    const TransformSettings& settings, FieldReport& report,
                                    bool wrapTail) noexcept HBA_NONBLOCKING {
    begin(inL, inR, outL, outR, captureSamples, settings, report, wrapTail);
    advanceTo(slices());
}

void GroupDelayTransformer::slice(int index) noexcept HBA_NONBLOCKING {
    const int n = fft_.size();
    const Ranges ranges(n, fft_.passes());
    if (index < 2 * ranges.channel) {
        const bool right = index >= ranges.channel;
        channelSlice(right ? index - ranges.channel : index, right);
        return;
    }
    index -= 2 * ranges.channel;
    auto& w = work_;
    const int cap = w.cap;
    auto& report = *w.report;
    auto* outL = w.outL;
    auto* outR = w.outR;
    if (index < ranges.copy) {
        for (int i = index * 2048; i < std::min(cap, (index + 1) * 2048); ++i) {
            w.inEnergy += static_cast<double>(w.inL[i]) * w.inL[i] + static_cast<double>(w.inR[i]) * w.inR[i];
            outL[i] = tailL_[static_cast<std::size_t>(i)];
            outR[i] = tailR_[static_cast<std::size_t>(i)];
        }
        return;
    }
    index -= ranges.copy;
    if (index < ranges.copy) {
        if (w.wrap)
            for (int i = cap + index * 2048; i < std::min(n, cap + (index + 1) * 2048); ++i) {
                const int signedTime = i <= (n + cap) / 2 ? i : i - n;
                const int dst = (signedTime % cap + cap) % cap;
                outL[dst] += tailL_[static_cast<std::size_t>(i)];
                outR[dst] += tailR_[static_cast<std::size_t>(i)];
            }
        return;
    }
    index -= ranges.copy;
    if (index < ranges.copy) {
        for (int i = index * 2048; i < std::min(cap, (index + 1) * 2048); ++i) {
            w.outEnergy += static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
            w.prePeak = std::max(w.prePeak, std::max(std::fabs(outL[i]), std::fabs(outR[i])));
        }

        return;
    }
    index -= ranges.copy;
    const auto& settings = w.settings;
    auto& gain = w.gain;
    if (index == 0) {
        const float inRms = static_cast<float>(std::sqrt(w.inEnergy / (2 * cap)));
        report.inputRms = inRms;
        const float outRms = static_cast<float>(std::sqrt(w.outEnergy / (2 * cap)));
        if (settings.crestSafe > 1.0e-4f && inRms > 1.0e-5f && outRms > 1.0e-5f) {
            const float rmsMatch = std::clamp(inRms / outRms, 0.25f, 3.0f);
            gain = 1.0f + settings.crestSafe * (rmsMatch - 1.0f);
        }

        report.crestTrimGain = gain;
    }
    const bool applyClip = settings.crestSafe > 0.05f && w.prePeak * gain > 0.72f;
    auto& finalPeak = report.outputPeak;
    constexpr double knee = .72, ceiling = .96;
    for (int i = index * 1024; i < std::min(cap, (index + 1) * 1024); ++i) {
        double l = static_cast<double>(outL[i] * gain);
        double r = static_cast<double>(outR[i] * gain);
        if (applyClip)
            hba::dsp::softClipLinked(l, r, knee, ceiling);
        outL[i] = static_cast<float>(l);
        outR[i] = static_cast<float>(r);
        finalPeak = std::max(finalPeak, std::max(std::fabs(outL[i]), std::fabs(outR[i])));
    }
}

void GroupDelayTransformer::cluster(float stereoSign, FieldReport* writeReport) noexcept HBA_NONBLOCKING {
    const auto& settings = work_.settings;
    const int n = fft_.size(), copyLen = work_.cap;
    const auto segmentCount = channel_.count;
    const auto maxMag = channel_.maxMag;
    const bool wrapTail = work_.wrap;
    const double twoPiOverN = kTwoPi / n;
    const float period = static_cast<float>(n);
    const float sr = static_cast<float>(std::max(8000.0, settings.sampleRate));
    const DelayField field(settings, stereoSign);
    auto order = std::span(order_).first(segmentCount);
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return segments_[static_cast<std::size_t>(a)].meanTau < segments_[static_cast<std::size_t>(b)].meanTau;
    });

    const float radius = settings.cohesion * settings.cohesion * 0.08f * static_cast<float>(copyLen);
    std::size_t cc = 0;
    for (const int idx : order) {
        auto& seg = segments_[static_cast<std::size_t>(idx)];
        const float segW = seg.peakAmp * seg.peakAmp;
        if (cc != 0 && (circularDist(seg.meanTau, clusters_[cc - 1].origTau, period) <= radius ||
                        static_cast<int>(cc) >= kMaxClusters)) {
            auto& cl = clusters_[cc - 1];
            const float totE = cl.energy + segW;
            if (totE > 1.0e-18f) {
                const float a0 = static_cast<float>(twoPiOverN) * cl.origTau;
                const float a1 = static_cast<float>(twoPiOverN) * seg.meanTau;
                const float mx = cl.energy * std::cos(a0) + segW * std::cos(a1);
                const float my = cl.energy * std::sin(a0) + segW * std::sin(a1);
                cl.origTau = static_cast<float>(wrapRange(std::atan2(my, mx) / twoPiOverN, static_cast<double>(n)));
                cl.centerBin = (cl.centerBin * cl.energy + seg.centerBin * segW) / totE;
                cl.energy = totE;
            }
            cl.peakAmp = std::max(cl.peakAmp, seg.peakAmp);
            seg.cluster = static_cast<int>(cc - 1);
        } else {
            seg.cluster = static_cast<int>(cc);
            clusters_[cc++] = {seg.meanTau, seg.meanTau, 0.0f, seg.peakAmp, seg.centerBin, segW};
        }
    }

    auto slots = std::span(slots_).first(cc);
    auto perm = std::span(perm_).first(cc);
    float maxClAmp = 1.0e-9f;
    for (std::size_t c = 0; c < cc; ++c) {
        slots[c] = std::clamp(clusters_[c].origTau, 0.0f, static_cast<float>(copyLen - 1));
        perm[c] = static_cast<int>(c);
        maxClAmp = std::max(maxClAmp, clusters_[c].peakAmp);
    }
    std::sort(slots.begin(), slots.end(), [](float a, float b) { return a < b; });

    const auto mode =
        static_cast<ReorderMode>(std::clamp(settings.reorderMode, 0, static_cast<int>(ReorderMode::count) - 1));
    if (cc > 1 && settings.reorder > 1.0e-6f && mode != ReorderMode::chrono) {
        switch (mode) {
        case ReorderMode::reverse:
            for (std::size_t c = 0; c < cc; ++c)
                perm[c] = static_cast<int>(cc - 1 - c);
            break;
        case ReorderMode::pitchUp:
        case ReorderMode::pitchDown:
        case ReorderMode::loudFirst:
        case ReorderMode::quietFirst: {
            const bool pitch = mode == ReorderMode::pitchUp || mode == ReorderMode::pitchDown;
            const bool descending = mode == ReorderMode::pitchDown || mode == ReorderMode::loudFirst;
            auto key = [&](int index) {
                const auto& cl = clusters_[static_cast<std::size_t>(index)];
                return pitch ? cl.centerBin : cl.peakAmp;
            };
            std::sort(perm.begin(), perm.end(), [&](int a, int b) {
                const auto x = key(a), y = key(b);
                return x == y ? a < b : (descending ? x > y : x < y);
            });
            break;
        }
        case ReorderMode::interleave:
            for (std::size_t c = 0; c < cc; ++c) {
                const std::size_t target = (c % 2 == 0) ? (c / 2) : (cc - 1 - c / 2);
                perm[c] = static_cast<int>(target);
            }
            break;
        case ReorderMode::shuffle: {
            std::uint32_t rng = 0x9e3779b9u ^ (static_cast<std::uint32_t>(settings.seed) * 2654435761u + 1u);
            for (std::size_t c = cc - 1; c > 0; --c) {
                const std::size_t j = static_cast<std::size_t>(nextU32(rng)) % (c + 1);
                std::swap(perm[c], perm[j]);
            }
            break;
        }
        case ReorderMode::chrono:
        case ReorderMode::count:
            break;
        }
    }

    const int divs = 4 << std::clamp(settings.snapDiv, 0, 3); // 4, 8, 16, 32 steps per capture
    const float gridStep = static_cast<float>(copyLen) / static_cast<float>(divs);
    const float lenF = static_cast<float>(copyLen);

    const double centerSample =
        settings.useFullFftCenter
            ? 0.5 * static_cast<double>(n - 1)
            : static_cast<double>(std::clamp(settings.center, 0.0f, 1.0f)) * static_cast<double>(copyLen - 1);
    const double srOverN = static_cast<double>(sr) / n;
    const double phaseChange = static_cast<double>(settings.phaseMix) * (settings.phaseScale - 1.0);

    // perm maps chronological slots to source indices.
    for (std::size_t slot = 0; slot < cc; ++slot) {
        auto& cl = clusters_[static_cast<std::size_t>(perm[slot])];
        float dt = mode == ReorderMode::chrono ? 0.0f : settings.reorder * (slots[slot] - cl.origTau);
        if (settings.snap > 1.0e-6f && gridStep > 1.0f) {
            const float snapped = std::round(cl.origTau / gridStep) * gridStep;
            dt += settings.snap * (snapped - cl.origTau);
        }
        if (std::fabs(settings.unfold) > 1.0e-6f) {
            const float ampNorm = cl.peakAmp / maxClAmp;
            dt += settings.unfold * (ampNorm - 0.5f) * 0.45f * lenF;
        }
        const double hz = cl.centerBin * srOverN;
        const double m = subMask(static_cast<float>(hz), settings.subPivotHz);
        const double relative = cl.origTau - centerSample;
        // The phase difference measures only the principal delay. A center near the other
        // end of a circular capture may place this cluster a full FFT period beyond it.
        const double principal = -wrapPi(-relative * twoPiOverN) / twoPiOverN;
        const double arrival = cl.origTau + m * (phaseChange * relative + dt) + field.fraction(hz, m) * lenF +
                               settings.uniformShiftSamples;
        const double target = wrapTail ? wrapRange(arrival, lenF) : std::clamp(arrival, 0.0, static_cast<double>(lenF));
        cl.targetTau = static_cast<float>(target);
        // An FFT-period wrap would put the event in the wrong place on a non-power-of-two bar.
        // Move complete periods at the cluster first, then fold residual tails at the seam.
        if (wrapTail && n != copyLen && m == 1.0)
            dt += static_cast<float>(target - arrival);
        cl.deltaTau = static_cast<float>(dt + phaseChange * (relative - principal));
    }

    if (writeReport != nullptr) {
        writeReport->captureSamples = copyLen;
        writeReport->fftSize = n;
        writeReport->clusterCount = static_cast<int>(cc);
        order = std::span(order_).first(cc);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            return clusters_[static_cast<std::size_t>(a)].peakAmp > clusters_[static_cast<std::size_t>(b)].peakAmp;
        });
        const int keep = std::min(static_cast<int>(cc), kMaxReportedClusters);
        writeReport->reportedCount = keep;
        for (int i = 0; i < keep; ++i) {
            const auto& cl = clusters_[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])];
            const float hz = cl.centerBin * sr / static_cast<float>(n);
            const float fNorm = freqToLogNorm(hz);
            writeReport->clusters[static_cast<std::size_t>(i)] = {
                .origNorm = std::clamp(cl.origTau / lenF, 0.0f, 1.0f),
                .targetNorm = cl.targetTau / lenF,
                .freqNorm = fNorm,
                .ampNorm = std::clamp(cl.peakAmp / maxClAmp, 0.0f, 1.0f),
                .subLocked = subMask(hz, settings.subPivotHz) == 0.0f,
            };
        }
        for (std::size_t s = 0; s < segmentCount; ++s) {
            const auto& seg = segments_[s];
            const float hz = seg.centerBin * sr / static_cast<float>(n);
            const int col =
                std::clamp(static_cast<int>(wrapRange(seg.meanTau / lenF, 1.0) * kSpecCols), 0, kSpecCols - 1);
            const int row = std::clamp(static_cast<int>(freqToLogNorm(hz) * (kSpecRows - 1)), 0, kSpecRows - 1);
            const float val = std::clamp(std::log1p(seg.peakAmp * 12.0f / maxMag) / std::log1p(12.0f), 0.0f, 1.0f);
            auto& cell = writeReport->spectrogram[static_cast<std::size_t>(row * kSpecCols + col)];
            cell = std::max(cell, val);
        }
    }
}

void GroupDelayTransformer::channelSlice(int index, bool right) noexcept HBA_NONBLOCKING {
    auto& c = channel_;
    const int n = fft_.size(), half = n / 2, copyLen = work_.cap;
    const Ranges ranges(n, fft_.passes());
    const auto& settings = work_.settings;
    const auto* in = right ? work_.inR : work_.inL;
    auto* out = right ? tailR_.data() : tailL_.data();
    const float stereoSign = right ? 1.f : -1.f;
    if (index == 0) {
        c = {};
        const DelayField field(settings, stereoSign);
        c.identity = !field.active && (settings.phaseScale == 1.0f || settings.phaseMix == 0.0f) &&
                     (settings.reorder == 0.0f || settings.reorderMode == static_cast<int>(ReorderMode::chrono)) &&
                     settings.unfold == 0.0f && settings.snap == 0.0f && settings.uniformShiftSamples == 0.0;
    }
    if (c.identity && (right || index >= ranges.channel - ranges.copy)) {
        if (index >= ranges.channel - ranges.copy) {
            const int first = (index - (ranges.channel - ranges.copy)) * 2048;
            for (int i = first; i < std::min(first + 2048, n); ++i)
                out[i] = i < copyLen && std::isfinite(in[i]) ? in[i] : 0.f;
        }
        return;
    }
    if (index < ranges.copy) {
        for (int i = index * 2048; i < std::min((index + 1) * 2048, n); ++i) {
            const auto u = static_cast<std::size_t>(i);
            re_[u] = i < copyLen && std::isfinite(in[i]) ? in[i] * tukeyWeight(i, copyLen, settings.taper) : 0.f;
            im_[u] = 0.f;
        }
        return;
    }
    index -= ranges.copy;
    const auto transform = [&](bool inverse) noexcept HBA_NONBLOCKING {
        if (index < ranges.reverse) {
            fft_.range(re_.data(), im_.data(), inverse, 0, index * kReverseSamples, (index + 1) * kReverseSamples);
            return;
        }
        const int chunk = index - ranges.reverse;
        const int early = kShortStages * ranges.shortStage;
        const bool small = chunk < early;
        const int part = small ? chunk : chunk - early;
        const int width = small ? kShortButterflies : kButterflies;
        const int stride = small ? ranges.shortStage : ranges.stage;
        const int pass = (small ? 1 : 1 + kShortStages) + part / stride;
        const int first = part % stride * width;
        fft_.range(re_.data(), im_.data(), inverse, pass, first, std::min(first + width, half));
    };
    if (index < ranges.fft) {
        transform(false);
        return;
    }
    index -= ranges.fft;
    auto& maxMag = c.maxMag;
    if (index < ranges.measure) {
        if (!index) {
            phase_[0] = std::atan2(im_[0], re_[0]);
            mag_[0] = std::fabs(re_[0]);
            tau_[0] = 0.0f;
        }
        const double nOverTwoPi = n / kTwoPi;
        for (int k = index * kMeasureBins + 1; k <= (index + 1) * kMeasureBins; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const double r = static_cast<double>(re_[uk]);
            const double im = static_cast<double>(im_[uk]);
            const double m = std::hypot(r, im);
            const double ph = std::atan2(im, r);
            const double dph = wrapPi(ph - static_cast<double>(phase_[uk - 1]));
            phase_[uk] = static_cast<float>(ph);
            mag_[uk] = static_cast<float>(m);
            tau_[uk] = static_cast<float>(wrapRange(-nOverTwoPi * dph, static_cast<double>(n)));
            if (m > maxMag)
                maxMag = static_cast<float>(m);
        }

        return;
    }
    index -= ranges.measure;
    if (index < ranges.smooth) {
        if (!index) {
            c.logFloor = std::log1p(maxMag * (0.0005f + 0.04f * settings.focus * settings.focus));
            smoothMag_[0] = mag_[0];
            smoothMag_[static_cast<std::size_t>(half)] = mag_[static_cast<std::size_t>(half)];
        }
        for (int k = index * 1024 + 1; k <= std::min((index + 1) * 1024, half - 1); ++k) {
            const auto uk = static_cast<std::size_t>(k);
            smoothMag_[uk] = 0.25f * mag_[uk - 1] + 0.5f * mag_[uk] + 0.25f * mag_[uk + 1];
        }

        return;
    }
    index -= ranges.smooth;
    if (index < ranges.peaks) {
        const int distance = std::max(2, static_cast<int>(std::round(static_cast<double>(half) / kMaxSegments)));
        for (int k = std::max(2, index * 512); k < (index + 1) * 512; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const float sm = smoothMag_[uk];
            if (sm >= smoothMag_[uk - 1] && sm > smoothMag_[uk + 1] && std::log1p(sm) >= c.logFloor &&
                k - c.lastPeak >= distance && c.count < kMaxSegments - 1) {
                if (c.lastPeak > 0) {
                    segments_[c.count++] = {c.lastValley, c.valley};
                    c.lastValley = c.valley;
                }
                c.lastPeak = k;
                c.valley = k + 1;
                c.minVal = smoothMag_[uk + 1];
            } else if (sm < c.minVal) {
                c.minVal = sm;
                c.valley = k;
            }
        }
        if (index + 1 == ranges.peaks)
            segments_[c.count++] = {c.lastValley, half + 1};
        return;
    }
    index -= ranges.peaks;
    const double twoPiOverN = kTwoPi / n;
    if (index < ranges.means) {
        auto& sumSin = c.sumSin;
        auto& sumCos = c.sumCos;
        auto& sumW = c.sumW;
        auto& sumKW = c.sumKW;
        auto& pk = c.pk;
        for (int k = index * 256 + 1; k <= (index + 1) * 256; ++k) {
            auto& seg = segments_[c.segment];
            const auto uk = static_cast<std::size_t>(k);
            segOfBin_[uk] = static_cast<std::uint16_t>(c.segment);
            const float m = mag_[uk];
            const double w = static_cast<double>(m) * static_cast<double>(m);
            const double ang = twoPiOverN * static_cast<double>(tau_[uk]);
            sumSin += w * std::sin(ang);
            sumCos += w * std::cos(ang);
            sumW += w;
            sumKW += w * static_cast<double>(k);
            if (m > pk)
                pk = m;

            if (k + 1 != seg.endBin)
                continue;
            seg.peakAmp = pk;
            if (sumW > 1.0e-18) {
                const double meanAng = std::atan2(sumSin, sumCos);
                seg.meanTau = static_cast<float>(wrapRange(meanAng / twoPiOverN, static_cast<double>(n)));
                seg.centerBin = static_cast<float>(sumKW / sumW);
            } else {
                seg.meanTau = 0.0f;
                seg.centerBin = 0.5f * static_cast<float>(seg.startBin + seg.endBin);
            }

            ++c.segment;
            sumSin = sumCos = sumW = sumKW = 0.;
            pk = 0.f;
        }
        return;
    }
    index -= ranges.means;
    if (!index) {
        cluster(stereoSign, right ? nullptr : work_.report);
        return;
    }
    if (c.identity)
        return;
    --index;
    if (index < ranges.phase) {
        const DelayField field(settings, stereoSign);
        const auto sr = static_cast<float>(std::max(8000., settings.sampleRate));
        const float lenF = static_cast<float>(copyLen);
        const double centerSample =
            settings.useFullFftCenter
                ? 0.5 * static_cast<double>(n - 1)
                : static_cast<double>(std::clamp(settings.center, 0.0f, 1.0f)) * static_cast<double>(copyLen - 1);
        const double srOverN = static_cast<double>(sr) / n;
        const double phaseChange = static_cast<double>(settings.phaseMix) * (settings.phaseScale - 1.0);

        auto& prevPhC = c.prevPhC;
        auto& prevCEff = c.prevCEff;
        auto& scaledRelPhase = c.scaledRelPhase;
        auto& prevDtCont = c.prevDtCont;
        auto& prevMask = c.prevMask;
        auto& unlockedBins = c.unlockedBins;
        auto& contDelayPhase = c.contDelayPhase;
        if (!index) {
            // DC keeps phase scaled consistently (c=0 -> strictly positive zero-phase cosine at DC).
            const double dcM = static_cast<double>(subMask(0.0f, settings.subPivotHz));
            const double dcCEff = 1.0 + dcM * phaseChange;
            prevPhC = static_cast<double>(phase_[0]);
            prevCEff = dcCEff;
            scaledRelPhase = dcCEff * static_cast<double>(phase_[0]);
            prevDtCont = field.fraction(0.0, dcM) * lenF;
            prevMask = dcM;

            re_[0] = mag_[0] * static_cast<float>(std::cos(scaledRelPhase));
            im_[0] = 0.0f;
        }
        for (int k = index * kPhaseBins + 1; k <= (index + 1) * kPhaseBins; ++k) {
            const auto uk = static_cast<std::size_t>(k);
            const double hz = static_cast<double>(k) * srOverN;
            const double m = subMask(static_cast<float>(hz), settings.subPivotHz);
            const double cEff = 1.0 + m * phaseChange;
            const double centerRamp = twoPiOverN * k * centerSample;
            const double phC = wrapPi(static_cast<double>(phase_[uk]) + centerRamp);
            scaledRelPhase += 0.5 * (prevCEff + cEff) * wrapPi(phC - prevPhC);
            prevPhC = phC;
            prevCEff = cEff;

            // Integrate the mask itself so a mixed-frequency cluster cannot displace its sub bins,
            // and the pivot transition has no frequency-times-mask-derivative delay spike.
            const double dtCont = field.fraction(hz, m) * lenF;
            contDelayPhase -= twoPiOverN * 0.5 * (prevDtCont + dtCont);
            prevDtCont = dtCont;
            unlockedBins += 0.5 * (prevMask + m);
            prevMask = m;
            const auto& cl = clusters_[static_cast<std::size_t>(segments_[segOfBin_[uk]].cluster)];
            const double offset = k * settings.uniformShiftSamples + unlockedBins * cl.deltaTau;
            const double newPhase = scaledRelPhase - centerRamp + contDelayPhase - twoPiOverN * offset;
            re_[uk] = mag_[uk] * static_cast<float>(std::cos(newPhase));
            im_[uk] = k == half ? 0.0f : mag_[uk] * static_cast<float>(std::sin(newPhase));
            const auto nk = static_cast<std::size_t>(n - k);
            re_[nk] = re_[uk];
            im_[nk] = -im_[uk];
        }

        return;
    }
    index -= ranges.phase;
    if (index < ranges.fft) {
        transform(true);
        return;
    }
    index -= ranges.fft;
    const int start = index * 2048;
    std::copy_n(re_.data() + start, std::min(2048, n - start), out + start);
}
} // namespace sk
