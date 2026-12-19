// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "spectrum.h"

#include <cmath>

namespace vl::ui {

namespace {
constexpr float kFloorDb = -78.0f; // black
constexpr float kTopDb = -4.0f;    // full brightness
constexpr float kSkirtDb = -15.0f; // how far the continuum sits below the partials

float brightness(float magnitude) {
    const float db = 20.0f * std::log10(std::max(magnitude, 1.0e-9f));
    return std::clamp((db - kFloorDb) / (kTopDb - kFloorDb), 0.0f, 1.0f);
}
} // namespace

StageSpectra::StageSpectra()
    : fft_(std::make_unique<hba::dsp::RealFft<kFftSize>>()), window_(std::make_unique<std::array<float, kFftSize>>()),
      re_(std::make_unique<std::array<float, kFftSize>>()), im_(std::make_unique<std::array<float, kFftSize>>()),
      mag_(std::make_unique<std::array<float, kFftSize>>()) {
    fft_->prepare(kFftSize);
    for (int i = 0; i < kFftSize; ++i) {
        const float ph = 6.2831853f * static_cast<float>(i) / static_cast<float>(kFftSize - 1);
        (*window_)[static_cast<std::size_t>(i)] = 0.5f - 0.5f * std::cos(ph);
    }
}

float StageSpectra::levelAt(StageTap tap, float spec) const {
    const float pos = std::clamp(spec, 0.0f, 1.0f) * static_cast<float>(kBands - 1);
    const int i = static_cast<int>(pos);
    const float f = pos - static_cast<float>(i);
    return level(tap, i) * (1.0f - f) + level(tap, i + 1) * f;
}

void StageSpectra::analyse(Model& model, StageTap tap) {
    const StageScope* scope = model.stageScope();
    auto& target = target_[static_cast<std::size_t>(tap)];
    if (scope == nullptr) {
        target.fill(0.0f);
        return;
    }

    auto& re = *re_;
    auto& im = *im_;
    auto& mag = *mag_;
    const std::uint64_t written = scope->read(tap, re.data(), static_cast<std::size_t>(kFftSize));
    auto& seen = seen_[static_cast<std::size_t>(tap)];
    if (written == seen) { // no new audio (bypassed, stopped, or the engine has not woken the taps yet): let it fade
        target.fill(0.0f);
        return;
    }
    seen = written;
    for (std::size_t i = 0; i < re.size(); ++i) {
        re[i] *= (*window_)[i];
        im[i] = 0.0f;
    }
    fft_->transformComplex(re.data(), im.data(), false);

    // Hann-windowed sine of amplitude 1 peaks at N/4.
    const float norm = 4.0f / static_cast<float>(kFftSize);
    const int bins = kFftSize / 2;
    for (int k = 0; k < bins; ++k) {
        const auto i = static_cast<std::size_t>(k);
        mag[i] = std::sqrt(re[i] * re[i] + im[i] * im[i]) * norm;
    }

    const float binHz = static_cast<float>(model.sampleRate()) / static_cast<float>(kFftSize);
    const float skirt = std::pow(10.0f, kSkirtDb / 20.0f);
    target.fill(0.0f);

    // Continuum: every band takes the loudest bin it covers, pushed down so partials stand clear of it.
    for (int b = 0; b < kBands; ++b) {
        const float lo = specToHz((static_cast<float>(b) - 0.5f) / static_cast<float>(kBands - 1)) / binHz;
        const float hi = specToHz((static_cast<float>(b) + 0.5f) / static_cast<float>(kBands - 1)) / binHz;
        const int k0 = std::clamp(static_cast<int>(std::floor(lo)), 1, bins - 2);
        const int k1 = std::clamp(static_cast<int>(std::ceil(hi)), k0, bins - 2);
        float peak = 0.0f;
        if (k1 - k0 <= 1) { // narrower than a bin: interpolate
            const float c = std::clamp(0.5f * (lo + hi), 1.0f, static_cast<float>(bins - 2));
            const auto i = static_cast<std::size_t>(c);
            const float f = c - static_cast<float>(i);
            peak = mag[i] * (1.0f - f) + mag[i + 1] * f;
        } else {
            for (int k = k0; k <= k1; ++k)
                peak = std::max(peak, mag[static_cast<std::size_t>(k)]);
        }
        target[static_cast<std::size_t>(b)] = brightness(peak * skirt);
    }

    // Partials: each spectral peak lands in the single band its interpolated frequency falls in,
    // so a harmonic reads as one crisp line however wide the analysis window smeared it.
    for (int k = 1; k < bins - 2; ++k) {
        const auto i = static_cast<std::size_t>(k);
        const float m = mag[i];
        if (m < 2.0e-5f || m < mag[i - 1] || m <= mag[i + 1])
            continue;
        const float a = mag[i - 1], c = mag[i + 1];
        const float denom = a - 2.0f * m + c;
        const float offset = std::abs(denom) > 1.0e-12f ? std::clamp(0.5f * (a - c) / denom, -0.5f, 0.5f) : 0.0f;
        const float hz = (static_cast<float>(k) + offset) * binHz;
        if (hz < kSpecLowHz * 0.9f || hz > kSpecHighHz)
            continue;
        const float pos = hzToSpec(hz) * static_cast<float>(kBands - 1);
        const int b = std::clamp(static_cast<int>(std::lround(pos)), 0, kBands - 1);
        const float lit = brightness(m);
        auto& cell = target[static_cast<std::size_t>(b)];
        cell = std::max(cell, lit);
        for (int d : {-1, 1}) { // a breath of spill keeps a line from aliasing between rows
            const int n = b + d;
            if (n >= 0 && n < kBands)
                target[static_cast<std::size_t>(n)] = std::max(target[static_cast<std::size_t>(n)], lit * 0.42f);
        }
    }
}

void StageSpectra::update(Model& model, float dt) {
    // Split the seven analyses across two ticks: plenty for the eye, half the cost.
    phase_ ^= 1;
    for (std::size_t t = 0; t < kStageTapCount; ++t) {
        if ((static_cast<int>(t) & 1) == phase_)
            analyse(model, static_cast<StageTap>(t));
    }

    const float rise = 1.0f - std::exp2(-dt / 0.018f);
    const float fall = 1.0f - std::exp2(-dt / 0.085f);
    lit_ = false;
    for (std::size_t t = 0; t < kStageTapCount; ++t) {
        float top = 0.0f;
        for (std::size_t b = 0; b < static_cast<std::size_t>(kBands); ++b) {
            float& s = shown_[t][b];
            const float target = target_[t][b];
            s += (target - s) * (target > s ? rise : fall);
            if (!(s >= 0.002f)) // also catches NaN
                s = 0.0f;
            top = std::max(top, s);
        }
        energy_[t] = top;
        lit_ = lit_ || top > 0.004f;
    }
}

} // namespace vl::ui
