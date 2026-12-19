// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "variety.h"

namespace kd::net {
namespace {
float dot(Values a, Values b) { return std::inner_product(a.begin(), a.end(), b.begin(), 0.f); }

// The fingerprint is already in the Overall vector, scaled according to the
// predicted instrument family. Ignore that scaling for the pair classifier.
float fine(const Analysis& a, const Analysis& b) {
    auto partials = [](const Analysis& v) { return Values(v.overall).subspan(145, 1100); };
    const auto x = partials(a), y = partials(b);
    return dot(x, y) / std::sqrt(dot(x, x) * dot(y, y));
}

float sameRole(const Scores& p, const Scores& q) {
    float sum = 0;
    for (Index i = 0; i < p.size(); ++i)
        sum += std::sqrt(p[i] * q[i]);
    return sum;
}

float sigmoid(float v) { return 1.f / (1.f + std::exp(-v)); }
void activate(std::span<float> v) {
    for (auto& x : v)
        x *= sigmoid(x);
}
} // namespace
float Variety::similarity(const Analysis& pin, const Analysis& other, float overall, Index rank) const {
    return prior[rank] * (1.f - repeat(pin, other, overall));
}
float Variety::repeat(const Analysis& pin, const Analysis& other, float overall) const {
    const auto& a = pin.profile;
    const auto& b = other.profile;
    const auto phase = phaseAgreement(a, b);
    std::array<float, 26> x{phase[0],
                            phase[1],
                            dot(pin.tone, other.tone),
                            fine(pin, other),
                            dot(a.cepstrum, b.cepstrum),
                            dot(pin.character[0], other.character[0]),
                            dot(pin.character[1], other.character[1]),
                            dot(pin.character[2], other.character[2]),
                            sameRole(pin.probability, other.probability),
                            overall,
                            dot(a.bass.peak, b.bass.peak),
                            dot(a.bass.sustain, b.bass.sustain),
                            dot(a.spectrum.peak, b.spectrum.peak),
                            dot(a.spectrum.sustain, b.spectrum.sustain)};
    for (Index i = 2; i < 14; ++i)
        x[i + 12] = std::log(std::max(1.e-5f, 1.f - x[i]));
    for (Index i = 0; i < x.size(); ++i)
        x[i] = (x[i] - mean[i]) / scale[i];
    std::array<float, 32> first;
    std::array<float, 16> second;
    std::array<float, 2> z;
    input.compute(x.data(), first.data());
    activate(first);
    hidden.compute(first.data(), second.data());
    activate(second);
    output.compute(second.data(), z.data());
    const auto score = sigmoid(z[0]) * sigmoid(z[1]);
    if (!std::isfinite(score))
        throw std::invalid_argument("Invalid Kindred comparison profile");
    return score;
}
} // namespace kd::net
