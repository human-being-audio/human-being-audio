// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "features.h"
#include "layout.h"
#include <array>
#include <memory>
#include <span>
#include <string_view>

namespace kd {

inline constexpr std::array<std::string_view, 17> kRoles{
    "Kick",       "Snare",      "Clap",       "Closed hat",    "Open hat",     "Tom",
    "Other drum", "Synth bass", "Synth keys", "Synth pad",     "Synth lead",   "Piano",
    "Harp",       "Recorder",   "Guitar",     "Electric bass", "Other pitched"};
using Scores = std::array<float, kRoles.size()>;
using Tone = std::array<float, 128>;
using Peers = std::array<float, 256>;
using Overall = std::array<float, 128 + 17 + 1100 + 40>;

enum class Match { overall, attack, body, tail, variety, instrument };
using Cancel = std::function<bool()>;
// Hosts can order exact score ties by full recording identity. This applies
// only to retrieval. The saved neighbourhood graph and layout stay stable.
using TieBreak = std::function<bool(std::size_t, std::size_t)>;

inline constexpr float kOneShotThresholdDefault = .34f;
inline constexpr float kUncheckedShot = -1.f;
struct Analysis {
    Profile profile;
    Scores probability; // timbre prior for search
    Scores category;    // file labels and classifier graph
    Tone tone;
    std::array<float, 96> instrument;
    Peers peers;
    Overall overall;
    std::array<std::array<float, 38>, 3> character;
    float oneShot = kUncheckedShot;
};

// The model owns one immutable copy of the trained weights shared by all scanners.
class Model {
  public:
    explicit Model(std::span<const unsigned char> bytes);

    // Always search all eligible sounds in the audio index. A position on the map is never an input.
    std::vector<Neighbor> nearby(std::span<const Analysis> items, std::size_t pin, Match match,
                                 std::span<const std::uint8_t> filter, const Cancel& cancel = {},
                                 const TieBreak& tie = {}) const;

  private:
    friend class Analyzer;
    bool vary(std::span<const Analysis> items, std::size_t pin, std::span<Neighbor> hits, const Cancel& cancel) const;
    struct Weights;
    std::shared_ptr<const Weights> weights;
};

// One per worker. File decoding, inference and indexing always run outside the audio callback.
class Analyzer {
  public:
    explicit Analyzer(const Model& model);
    ~Analyzer();
    [[nodiscard]] Analysis analyze(std::span<const float> mono, int sampleRate);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace kd
