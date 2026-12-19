// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "motion.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace kd {
namespace {
using Row = std::span<const float>;
using std::size_t;
float countOf(Row x) { return static_cast<float>(x.size()); }
float average(Row x) { return std::accumulate(x.begin(), x.end(), 0.f) / countOf(x); }
float deviation(Row x, float mean) {
    float sum = 0;
    for (float v : x)
        sum += (v - mean) * (v - mean);
    return std::sqrt(sum / countOf(x));
}
float peak(Row x) { return *std::max_element(x.begin(), x.end()); }
size_t maximum(Row x) { return static_cast<size_t>(std::max_element(x.begin(), x.end()) - x.begin()); }
float motion(Row x) {
    float sum = 0;
    for (size_t i = 1; i < x.size(); ++i)
        sum += std::abs(x[i] - x[i - 1]);
    return sum / (countOf(x) - 1);
}

// Full audio and first difference, in interleaved feature order. The second channel can
// reveal several high-frequency impacts over a single continuous low drum resonance.
void attack(Row wave, size_t channel, std::span<float, 162> dst) {
    constexpr size_t block = 24; // 0.5 ms at 48 kHz
    std::array<float, 384> energy, integral;
    float crest = 0, sum = 0;
    for (size_t j = 0; j < energy.size(); ++j) {
        float square = 0;
        for (size_t i = j * block; i < (j + 1) * block; ++i) {
            const float v = channel == 0 ? wave[i] : wave[i] - wave[i == 0 ? 0 : i - 1];
            crest = std::max(crest, std::abs(v));
            square += v * v;
        }
        energy[j] = std::sqrt(square / block);
        sum += energy[j];
        integral[j] = sum;
    }
    const float area = std::max(sum, 1.e-12f);
    const auto top = maximum(energy);
    const float high = energy[top];
    const auto found = std::find_if(energy.begin(), energy.end(), [high](float x) { return x > .1f * high; });
    const size_t onset = found == energy.end() ? 0 : static_cast<size_t>(found - energy.begin());
    size_t column = channel;
    auto emit = [&](float v) {
        dst[column] = v;
        column += 2;
    };
    emit(static_cast<float>(onset));
    emit(static_cast<float>(top));
    emit(static_cast<float>(top - onset));
    emit(crest / (1.e-10f + high));
    emit(area / (1.e-10f + high));
    for (float q : {.05f, .2f, .5f, .8f, .95f}) {
        const auto p = std::lower_bound(integral.begin(), integral.end(), q * area);
        emit(p == integral.end() ? 0.f : static_cast<float>(p - integral.begin()));
    }
    for (float& e : energy)
        e = std::sqrt(e / std::max(high, 1.e-12f));
    size_t lo = 0;
    for (size_t hi : std::array<size_t, 3>{48, 144, 384}) {
        const auto band = Row(energy).subspan(lo, hi - lo);
        const float mean = average(band);
        emit(mean);
        emit(deviation(band, mean));
        emit(peak(band));
        emit(motion(band));
        for (size_t lag : std::array<size_t, 3>{2, 6, 14}) {
            float least = 1, greatest = -1, power = 0;
            for (size_t t = lag; t < band.size(); ++t) {
                const float d = band[t] - band[t - lag];
                greatest = std::max(greatest, d);
                least = std::min(least, d);
                power += d * d;
            }
            emit(greatest);
            emit(least);
            emit(power / static_cast<float>(band.size() - lag));
        }
        lo = hi;
    }
    for (size_t i = 0; i < 16; ++i) {
        const auto* first = energy.data() + i * 8;
        const auto ends = std::minmax_element(first, first + 8);
        dst[98 + channel * 16 + i] = *ends.first;
        dst[130 + channel * 16 + i] = *ends.second;
    }
}

template <size_t Bands, size_t Frames> using Spectrum = std::array<std::array<float, Frames>, Bands>;
using Upper = Spectrum<12, 100>;
using Low = Spectrum<40, 50>;

// Record band motion, the strongest frame and the number of frames within 10 dB.
void summaries(const Upper& bands, std::span<float, 216> output) {
    size_t lo = 0, base = 0;
    for (size_t hi : std::array<size_t, 6>{3, 7, 14, 29, 54, 100}) {
        for (size_t i = 0; i < bands.size(); ++i) {
            const auto x = Row(bands[i]).subspan(lo, hi - lo);
            output[base + i] = peak(x);
            output[base + 12 + i] = average(x);
            output[base + 24 + i] = motion(x);
        }
        base += 36;
        lo = hi;
    }
}
template <size_t n, size_t frames> void persistence(const Spectrum<n, frames>& bands, std::span<float, n * 3> dst) {
    for (size_t i = 0; i < n; ++i) {
        const auto& x = bands[i];
        const auto where = maximum(x);
        const float top = x[where];
        dst[i] = top;
        dst[n + i] = static_cast<float>(where);
        dst[2 * n + i] =
            static_cast<float>(std::count_if(x.begin(), x.end(), [top](float v) { return v > top - .25f; }));
    }
}

// The 100 ms windows arrive every 20 ms. Follow the strongest partial with
// a quadratic fit in log power, including the strength of the first secondary mode.
void resonance(const Low& bass, std::span<float, 93> dst) {
    std::array<float, 50> hz;
    for (size_t t = 0; t < hz.size(); ++t) {
        size_t best = 0;
        for (size_t b = 1; b < bass.size(); ++b)
            if (bass[b][t] > bass[best][t])
                best = b;
        const float m = bass[best][t];
        float pos = static_cast<float>(best);
        if (best > 0 && best + 1 < bass.size()) {
            const float l = bass[best - 1][t], r = bass[best + 1][t];
            pos += std::clamp(.5f * (r - l) / std::max(2.f * m - l - r, 1.e-6f), -.5f, .5f);
        }
        hz[t] = 10.f * (2.f + pos);
        if (t < 15) {
            dst[t] = hz[t];
            dst[15 + t] = m;
            if (t != 0) {
                dst[29 + t] = hz[t] - hz[t - 1];
                dst[43 + t] = m - dst[14 + t];
            }
        }
    }
    size_t lo = 0, base = 58;
    for (size_t hi : std::array<size_t, 5>{3, 7, 13, 25, 50}) {
        std::array<float, 40> peaks;
        for (size_t i = 0; i < peaks.size(); ++i)
            peaks[i] = peak(Row(bass[i]).subspan(lo, hi - lo));
        const size_t first = maximum(peaks);
        float total = 0, energy = 0, strongest = -2;
        size_t second = 0;
        for (size_t i = 0; i < peaks.size(); ++i) {
            const float a = std::pow(10.f, 2 * (peaks[i] - peaks[first]));
            total += a;
            energy += a * a;
            if ((i + 3 <= first || i >= first + 3) && peaks[i] > strongest) {
                second = i;
                strongest = peaks[i];
            }
        }
        const auto q = Row(hz).subspan(lo, hi - lo);
        const float mean = average(q);
        dst[base++] = static_cast<float>(first);
        dst[base++] = static_cast<float>(second);
        dst[base++] = strongest - peaks[first];
        dst[base++] = mean;
        dst[base++] = deviation(q, mean);
        dst[base++] = q.back() - q.front();
        dst[base++] = energy / (total * total);
        lo = hi;
    }
}
} // namespace

void describeMotion(std::span<const float, 48000> audio, Features& f) {
    auto out = std::span(f.motion);
    attack(audio, 0, out.first<162>());
    attack(audio, 1, out.first<162>());
    Upper bands;
    for (size_t i = 0; i < bands.size(); ++i) {
        auto& bins = bands[i];
        bins.fill(-1.f);
        for (size_t b = 0; b < 8; ++b) {
            const auto* row = f.views.data() + (i * 8 + b) * 100;
            for (size_t j = 0; j < bins.size(); ++j)
                bins[j] = std::max(bins[j], row[j]);
        }
    }
    Low bass;
    for (size_t i = 0; i < bass.size(); ++i)
        for (size_t t = 0; t < bass[i].size(); ++t)
            bass[i][t] = f.views[9600 + i * 100 + t * 2];
    summaries(bands, out.subspan<162, 216>());
    persistence(bands, out.subspan<378, 36>());
    persistence(bass, out.subspan<414, 120>());
    resonance(bass, out.subspan<534>());
}
} // namespace kd
