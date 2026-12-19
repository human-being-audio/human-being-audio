// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <array>
#include <memory>
#include <cstdint>
#include <span>

namespace kd {

template <std::size_t Bands> struct Envelope {
    std::array<float, Bands> peak, sustain;
};

// Distinguish a processed copy of a performance from another take.
struct Profile {
    std::array<std::uint8_t, 1200> phase;
    Envelope<40> bass;
    Envelope<96> spectrum;
    std::array<float, 40> cepstrum;
};

std::array<float, 2> phaseAgreement(const Profile& a, const Profile& b);

struct Features {
    std::array<float, 2 * 96 * 100> views; // channel, band, time (10 ms steps)
    std::array<float, 627> motion;
    std::array<float, 1100> fingerprint;
    Profile profile;
    std::array<std::array<float, 38>, 3> character; // attack, body, tail
};

// Offline only. Reuse one instance per worker. Invalid or uninformative audio throws
// std::invalid_argument and the caller must discard that sample's output.
class FeatureExtractor {
  public:
    FeatureExtractor();
    ~FeatureExtractor();
    void extract(std::span<const float> mono, int sampleRate, Features& dest);

  private:
    struct Workspace;
    std::unique_ptr<Workspace> work;
};

} // namespace kd
