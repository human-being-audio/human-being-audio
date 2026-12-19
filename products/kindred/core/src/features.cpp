// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/features.h>
#include "motion.h"

#define POCKETFFT_NAMESPACE kd_fft
#define POCKETFFT_CACHE_SIZE 4
#define POCKETFFT_NO_MULTITHREADING
// The reference STFT uses separate multiplies and adds. FMA changes near-silent log bins.
#if defined(__clang__)
#pragma clang fp contract(off)
#endif
#include <pocketfft_hdronly.h>
#if defined(__clang__)
#pragma clang fp contract(on)
#endif

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace kd {
namespace {
using std::size_t;
using Audio = std::span<const float>;

constexpr size_t kLength = 48000;
constexpr size_t kFrames = 100;
constexpr size_t kBands = 96;
constexpr size_t kLongWindow = 4800;
constexpr size_t kBatch = 8;
constexpr size_t kBatchSamples = kBatch * kLongWindow;

void normalize(std::span<float> data, float minimum = 1.e-9f) {
    const float norm = static_cast<float>(std::sqrt(std::inner_product(data.begin(), data.end(), data.begin(), 0.)));
    if (!(norm >= minimum) || !std::isfinite(norm))
        throw std::invalid_argument("Not enough spectral variation.");
    for (float& v : data)
        v /= norm;
}

// Independent maxima keep the long waveform and power reductions vectorizable.
template <class Magnitude = std::identity> float peakOf(Audio x, Magnitude magnitude = {}) {
    std::array<float, kBatch> maxima{};
    size_t i = 0;
    for (; i + kBatch <= x.size(); i += kBatch)
        for (size_t j = 0; j < kBatch; ++j)
            maxima[j] = std::max(maxima[j], magnitude(x[i + j]));
    float peak = *std::max_element(maxima.begin(), maxima.end());
    for (; i < x.size(); ++i)
        peak = std::max(peak, magnitude(x[i]));
    return peak;
}

struct Hit {
    Audio samples;
    float peak;
    size_t onset;
};

Hit locate(Audio x, size_t rate) {
    const auto peak =
        peakOf(x, [](float v) { return std::isfinite(v) ? std::abs(v) : std::numeric_limits<float>::infinity(); });
    if (!std::isfinite(peak))
        throw std::invalid_argument("Non-finite sample.");
    if (peak == 0.f || (rate == kLength && peak < 1.e-5f))
        throw std::invalid_argument("Sample is silent.");

    const float threshold = .01f * peak;
    const auto first = static_cast<size_t>(
        std::find_if(x.begin(), x.end(), [threshold](float v) { return std::abs(v) >= threshold; }) - x.begin());
    const size_t preRoll = rate / 200;
    const auto start = first > preRoll ? first - preRoll : 0;
    const auto hit = x.subspan(start, std::min(rate, x.size() - start));

    // A single impulse has a flat spectrum. Resampling or FFT roundoff must never give it a fingerprint.
    const float resolution = std::abs(x[first]) * std::numeric_limits<float>::epsilon();
    for (size_t i = 0; i < hit.size(); ++i)
        if (i != first - start && std::abs(hit[i]) > resolution)
            return {hit, peak, first};
    throw std::invalid_argument("An isolated impulse has no spectral variation.");
}

// I0 of the Kaiser window at beta 5. Its constant denominator cancels at DC normalization.
double kaiser(double distance) {
    const double a = 6.25 * (1. - distance * distance);
    double sum = 1., term = 1.;
    for (int k = 1; k <= 17; ++k) {
        term *= a / (k * k);
        sum += term;
    }
    return sum;
}

struct Resampler {
    size_t up = 0, down = 0, half = 0, taps = 0;
    std::vector<float> kernel, padded, result;

    // The training resampler uses firwin(20 * max(up, down) + 1, 1 / max(up, down)).
    void prepare(size_t rate) {
        const auto divisor = std::gcd(rate, kLength);
        if (!kernel.empty() && up == kLength / divisor && down == rate / divisor)
            return;
        kernel.clear();
        up = kLength / divisor;
        down = rate / divisor;
        const auto scale = std::max(up, down);
        half = 10 * scale;
        taps = 2 * half / up + 1;
        std::vector<double> wing(half + 1);
        wing[0] = kaiser(0.);
        double sum = wing[0];
        for (size_t i = 1; i <= half; ++i) {
            const double x = std::numbers::pi * static_cast<double>(i) / static_cast<double>(scale);
            wing[i] = std::sin(x) / x * kaiser(static_cast<double>(i) / static_cast<double>(half));
            sum += 2. * wing[i];
        }
        kernel.assign(up * taps, 0.f);
        for (size_t i = 0; i <= 2 * half; ++i) {
            const auto at = (i % up + 1) * taps - 1 - i / up;
            kernel[at] = static_cast<float>(wing[i < half ? half - i : i - half] / sum) * static_cast<float>(up);
        }
    }

    Audio convert(Audio mono, size_t rate, size_t first) {
        prepare(rate);
        // Keep the phase of the original full-file grid when skipping leading silence.
        const auto margin = rate / 25;
        const auto lo = first > margin ? (first - margin) / down * down : 0;
        const auto x = mono.subspan(lo, std::min(mono.size(), first + rate + margin) - lo);
        padded.assign(x.size() + 2 * taps, 0.f);
        std::copy(x.begin(), x.end(), padded.data() + taps - 1);
        result.resize((x.size() * up + down - 1) / down);
        size_t pos = half;
        for (auto& y : result) {
            const auto* filter = kernel.data() + pos % up * taps;
            const auto* input = padded.data() + pos / up;
            y = std::inner_product(filter, filter + taps, input, 0.f);
            pos += down;
        }
        return result;
    }
};

struct Triangle {
    size_t first;
    std::vector<float> weights;
};

struct Bank {
    std::vector<float> window;
    std::vector<Triangle> triangles;

    explicit Bank(size_t n) : window(n) {
        for (size_t i = 0; i < n; ++i) {
            const auto phase = 2. * std::numbers::pi * static_cast<double>(i) / static_cast<double>(n - 1);
            window[i] = static_cast<float>(.5 - .5 * std::cos(phase));
        }
    }

    // Normalize each triangle on the log-mel grid by its discrete area.
    void add(double lo, double hi, size_t count) {
        const double base = std::log1p(lo / 700.);
        const double delta = (std::log1p(hi / 700.) - base) / static_cast<double>(count + 1);
        const auto edge = [&](size_t i) {
            return 700. * std::expm1(base + delta * static_cast<double>(i)) * static_cast<double>(window.size()) /
                   kLength;
        };
        for (size_t i = 0; i < count; ++i) {
            const auto left = edge(i), center = edge(i + 1), right = edge(i + 2);
            const auto first = static_cast<size_t>(std::ceil(left));
            const auto last = static_cast<size_t>(std::floor(right));
            const auto weight = [&](double bin) {
                return std::min((bin - left) / (center - left), (right - bin) / (right - center));
            };
            double area = 0.;
            for (size_t b = first; b <= last; ++b)
                area += weight(static_cast<double>(b));
            auto& triangle = triangles.emplace_back(Triangle{first, {}});
            triangle.weights.reserve(last - first + 1);
            for (size_t b = first; b <= last; ++b)
                triangle.weights.push_back(static_cast<float>(weight(static_cast<double>(b)) / area));
        }
    }
};

void smooth(Audio x, std::span<float> out, int radius) {
    // scipy.ndimage's reflect mode repeats the edge sample.
    const auto n = static_cast<int>(x.size());
    const auto reflected = [&](int i) { return x[static_cast<size_t>(i < 0 ? -1 - i : (i >= n ? n * 2 - 1 - i : i))]; };
    double sum = 0.;
    for (int i = -radius; i < radius; ++i)
        sum += reflected(i);
    for (int i = 0; i < n; ++i) {
        sum += reflected(i + radius);
        // Both inputs are nonnegative. Sliding past an isolated peak can leave a tiny negative residual.
        out[static_cast<size_t>(i)] = static_cast<float>(std::max(sum, 0.) / (2 * radius + 1));
        sum -= reflected(i - radius);
    }
}

void whiten(Audio x, std::span<float> out, int radius) {
    std::array<float, 700> local, logRatio;
    smooth(x, local, radius);
    for (size_t i = 0; i < x.size(); ++i)
        logRatio[i] = std::log1p(x[i] / (local[i] + 1.e-8f));
    smooth({logRatio.data(), x.size()}, out, radius);
    for (size_t i = 0; i < x.size(); ++i)
        out[i] = (logRatio[i] - out[i]) * std::pow(local[i] / (local[i] + 1.e-6f), .33f);
}

// The long view separates low resonances at 10 Hz. Preserve each band's
// strongest frame and its sum in frames within 20 dB of the strongest band.
template <size_t bands> void envelope(Envelope<bands>& out, const float* view, size_t stride) {
    std::array<float, kFrames> levels;
    levels.fill(-1.f);
    for (size_t i = 0; i < bands; ++i) {
        for (size_t j = 0; j < kFrames; j += stride)
            levels[j] = std::max(levels[j], view[i * kFrames + j]);
    }
    const float threshold = *std::max_element(levels.begin(), levels.end()) - .5f;
    for (size_t i = 0; i < bands; ++i) {
        float peak = -1.f, total = 0.f;
        const auto* row = view + i * kFrames;
        for (size_t j = 0; j < kFrames; j += stride) {
            peak = std::max(peak, row[j]);
            if (levels[j] >= threshold)
                total += std::exp2((row[j] - 1.f) * 3.32192809489f);
        }
        out.peak[i] = std::exp2(peak * 3.32192809489f);
        out.sustain[i] = total;
    }
    normalize(out.peak);
    normalize(out.sustain);
}

void character(Features& f) {
    size_t start = kFrames;
    for (size_t b = 0; b < kBands; ++b)
        for (size_t t = 0; t < start; ++t)
            if (f.views[b * kFrames + t] >= .7f)
                start = t;

    constexpr std::array<size_t, 4> edges{0, 3, 16, 100};
    for (size_t part = 0; part < f.character.size(); ++part) {
        auto& out = f.character[part];
        out.fill(0.f);
        const auto length = edges[part + 1] - edges[part];
        std::array<float, kFrames> energy{};
        for (size_t i = 0; i < length; ++i) {
            const auto t = start + edges[part] + i;
            if (t >= kFrames)
                break;
            float peak = 0.f;
            for (size_t b = 0; b < 32; ++b) {
                const float* p = f.views.data() + b * 3 * kFrames + t;
                const float level = ((p[0] + 1.f) + (p[kFrames] + 1.f) + (p[kFrames * 2] + 1.f)) / 6.f;
                out[b] += level;
                peak = std::max(peak, level);
            }
            energy[i] = std::max(0.f, (peak - .25f) / .75f);
        }
        for (size_t b = 0; b < 32; ++b)
            out[b] /= static_cast<float>(length);
        // Three consecutive subsegments, with any extra frames assigned to the first ones.
        auto* p = energy.data();
        for (size_t i = 0; i < 3; ++i) {
            const auto count = (length + 2 - i) / 3;
            out[32 + i] = std::accumulate(p, p + count, 0.f) / static_cast<float>(count);
            p += count;
        }
        out[35] = *std::max_element(energy.data(), p);
        out[36] = 1.f - out[35];
        out[37] = 1.f - std::accumulate(energy.data(), p, 0.f) / static_cast<float>(length);
        for (size_t i = 32; i < out.size(); ++i)
            out[i] *= .86f;
        normalize(out);
    }
}

} // namespace

struct FeatureExtractor::Workspace {
    Resampler resampler;
    Bank transient{1536}, bass{kLongWindow};
    std::array<float, kLength + kLongWindow> padded{};
    std::array<float, std::max(kLength, kBatchSamples)> packed{};
    std::array<float, std::max(kLength / 2 + 1, kBatchSamples)> scratch;
    std::array<float, kBands * kFrames> energy;

    Workspace() {
        transient.add(20., 8000., 64);
        transient.add(8000., 22000., 32);
        bass.add(410., 22000., 56);
    }

    float* wave() { return padded.data() + kLongWindow / 2; }

    size_t align(Audio mono, size_t rate) {
        auto hit = locate(mono, rate);
        if (rate != kLength)
            hit = locate(resampler.convert(mono, rate, hit.onset), kLength);
        const auto length = hit.samples.size();
        for (size_t i = 0; i < length; ++i)
            wave()[i] = hit.samples[i] / hit.peak;
        std::fill(wave() + length, wave() + kLength, 0.f);
        auto active = length;
        while (active > 0 && wave()[active - 1] == 0.f)
            --active;
        return active;
    }

    // Transpose during the FFT so each filter runs across adjacent frames.
    // In FFTPACK storage only DC and Nyquist lack an imaginary component.
    template <size_t lanes> void power(const float* input, size_t n, size_t batch) {
        constexpr auto real = sizeof(float);
        kd_fft::r2r_fftpack({batch, n}, {static_cast<std::ptrdiff_t>(n * real), real}, {real, real * lanes}, {1}, true,
                            true, input, packed.data(), 1.f);
        for (size_t j = 0; j < lanes; ++j) {
            const float dc = packed[j];
            const float nyquist = packed[(n - 1) * lanes + j];
            scratch[j] = dc * dc;
            scratch[n / 2 * lanes + j] = nyquist * nyquist;
        }
        for (size_t i = 1; i < n / 2; ++i)
            for (size_t j = 0; j < lanes; ++j) {
                const float re = packed[(2 * i - 1) * lanes + j];
                const float im = packed[2 * i * lanes + j];
                scratch[i * lanes + j] = re * re + im * im;
            }
    }

    void project(const Bank& bank, size_t first, size_t hop, size_t count) {
        const auto n = bank.window.size();
        // Preserve the reference FFT's vector groups, including its shorter final group.
        const auto batch = std::min(kBatch, kLength / hop - first);
        for (size_t j = 0; j < count; ++j) {
            const auto* input = wave() + (first + j) * hop - n / 2;
            auto* frame = scratch.data() + j * n;
            for (size_t i = 0; i < n; ++i)
                frame[i] = input[i] * bank.window[i];
        }
        std::fill(scratch.data() + count * n, scratch.data() + batch * n, 0.f);
        power<kBatch>(scratch.data(), n, batch);

        // The long view resolves 20–410 Hz at 10 Hz spacing before its first mel band.
        const auto direct = kBands - bank.triangles.size();
        for (size_t b = 0; b < direct; ++b)
            std::copy_n(scratch.data() + (b + 2) * kBatch, count, energy.data() + b * kFrames + first);
        size_t b = direct;
        for (const auto& triangle : bank.triangles) {
            const auto* source = scratch.data() + triangle.first * kBatch;
            std::array<float, kBatch> sums{};
            for (float weight : triangle.weights) {
                for (size_t j = 0; j < kBatch; ++j)
                    sums[j] += source[j] * weight;
                source += kBatch;
            }
            std::copy_n(sums.data(), count, energy.data() + b * kFrames + first);
            ++b;
        }
    }

    void view(const Bank& bank, size_t active, size_t repeat, float* out) {
        const size_t hop = kLength / kFrames * repeat;
        const auto frames = std::min(kFrames / repeat, (active - 1 + bank.window.size() / 2) / hop + 1);
        for (size_t first = 0; first < frames; first += kBatch)
            project(bank, first, hop, std::min(kBatch, frames - first));
        float peak = 0.f;
        for (size_t b = 0; b < kBands; ++b) {
            const auto* row = energy.data() + b * kFrames;
            peak = std::max(peak, peakOf({row, frames}));
        }
        if (!(peak > 0.f))
            throw std::invalid_argument("No power in the analysis bands.");
        for (size_t b = 0; b < kBands; ++b) {
            auto* row = out + b * kFrames;
            for (size_t t = 0; t < frames; ++t) {
                const float p = std::max(energy[b * kFrames + t] / peak, 1.e-8f);
                row[repeat * t] = 1.f + .25f * std::log10(p);
                if (repeat == 2)
                    row[repeat * t + 1] = row[repeat * t];
            }
            std::fill(row + repeat * frames, row + kFrames, -1.f);
        }
    }

    void fingerprint(std::span<float> out, Profile& profile) {
        power<1>(wave(), kLength, 1);
        const auto peak = peakOf({scratch.data(), kLength / 2 + 1});
        if (!(peak >= 1.e-10f))
            throw std::invalid_argument("No spectral power.");
        // Two ternary signs per frequency. Save one bin in ten, omitting DC.
        const float gate = std::sqrt(peak) * .0025f;
        const auto code = [gate](float x) -> unsigned { return x > gate ? 1u : x < -gate ? 2u : 0u; };
        profile.phase.fill(0);
        for (size_t i = 1; i < 2400; ++i) {
            const unsigned pair = code(packed[20 * i - 1]) | (code(packed[20 * i]) << 2);
            profile.phase[i / 2] |= static_cast<std::uint8_t>(pair << ((i % 2) * 4));
        }
        // Preserve 5 Hz detail below 2 kHz. Above that, pool into 20 Hz bands up to 16 kHz.
        for (size_t i = 0; i < 3200; ++i) {
            float sum = 0.f;
            for (size_t j = 0; j < 5; ++j)
                sum += scratch[i * 5 + j];
            scratch[i] = sum / 5.f / peak;
        }
        for (size_t i = 0; i < 700; ++i) {
            const auto* p = scratch.data() + 400 + 4 * i;
            scratch[400 + i] = (p[0] + p[1] + p[2] + p[3]) * .25f;
        }
        whiten({scratch.data(), 400}, out.first(400), 15);
        whiten({scratch.data() + 400, 700}, out.subspan(400), 8);
        normalize(out, 1.e-6f);
    }

    void cepstrum(Features& f) {
        const kd_fft::stride_t strides{kFrames * sizeof(float), sizeof(float)};
        kd_fft::dct({kBands, kFrames}, strides, strides, {0}, 2, f.views.data(), scratch.data(),
                    1.f / std::sqrt(2.f * kBands), true);
        for (size_t b = 0; b < 20; ++b) {
            const auto* row = scratch.data() + (b + 1) * kFrames;
            const float mean = std::accumulate(row, row + kFrames, 0.f) / kFrames;
            float variance = 0.f;
            for (size_t t = 0; t < kFrames; ++t)
                variance += (row[t] - mean) * (row[t] - mean);
            f.profile.cepstrum[b] = mean;
            f.profile.cepstrum[b + 20] = std::sqrt(variance / kFrames);
        }
        normalize(f.profile.cepstrum);
    }
};

FeatureExtractor::FeatureExtractor() : work(std::make_unique<Workspace>()) {}
FeatureExtractor::~FeatureExtractor() = default;

void FeatureExtractor::extract(Audio mono, int sampleRate, Features& dest) {
    if (mono.empty() || sampleRate < 8000 || sampleRate > 768000)
        throw std::invalid_argument("Expected mono audio at 8 to 768 kHz.");
    const auto active = work->align(mono, static_cast<size_t>(sampleRate));
    work->view(work->transient, active, 1, dest.views.data());
    work->view(work->bass, active, 2, dest.views.data() + kBands * kFrames);
    describeMotion(std::span<const float, 48000>{work->wave(), kLength}, dest);
    work->fingerprint(dest.fingerprint, dest.profile);
    envelope(dest.profile.bass, dest.views.data() + 9600, 2);
    envelope(dest.profile.spectrum, dest.views.data(), 1);
    work->cepstrum(dest);
    character(dest);
}

// Compare short phase sketches at every circular lag in a 100 ms period.
// The FFT is real, with DC and Nyquist omitted. A sign flip is harmless.
std::array<float, 2> phaseAgreement(const Profile& a, const Profile& b) {
    constexpr size_t size = 4800;
    constexpr std::ptrdiff_t stride = sizeof(float);
    std::array<float, size> frequency{}, lags;
    constexpr float values[]{0.f, 1.f, -1.f, 0.f};
    float powerA = 0, powerB = 0, shared = 0;
    for (size_t bin = 1; bin < size / 2; ++bin) {
        const auto shift = 4 * (bin % 2);
        const auto x = a.phase[bin / 2] >> shift, y = b.phase[bin / 2] >> shift;
        const float ar = values[x & 3], ai = values[(x >> 2) & 3], br = values[y & 3], bi = values[(y >> 2) & 3];
        frequency[2 * bin - 1] = ar * br + ai * bi;
        frequency[2 * bin] = ai * br - ar * bi;
        const float pa = ar * ar + ai * ai, pb = br * br + bi * bi;
        powerA += pa;
        powerB += pb;
        shared += pa * pb;
    }
    kd_fft::r2r_fftpack({size}, {stride}, {stride}, {0}, false, false, frequency.data(), lags.data(), .5f);
    float peak = 0;
    for (auto v : lags)
        peak = std::max(peak, std::abs(v));
    return {peak / std::sqrt(std::max(.5f, .5f * shared)), peak / std::sqrt(std::max(1.f, powerA * powerB))};
}
} // namespace kd
