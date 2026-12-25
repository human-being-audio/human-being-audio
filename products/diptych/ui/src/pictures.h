// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the pictures draw, read from the formulas the engine plays (dp/circuit.h: CircuitResponse, each model's exact
// response through the wiring): each filter's own curve in each channel, and what the circuit makes of the two, on
// a log grid sized for the narrowest resonance. Nothing here has a formula of its own.
#pragma once

#include "theme.h"

#include "dp/circuit.h"

#include <hba/kit/graph.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace dp::ui {

// The response pictures' frequency axis: 20 Hz to 20 kHz, log, and how many points a curve has.
inline constexpr float kLowHz = 20.0f, kHighHz = 20000.0f;
inline constexpr int kCurvePoints = 240;
inline const hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};
float gridHz(int i, int points = kCurvePoints); // the i-th point's frequency

// The magnitude axis of the response pictures, dB.
inline constexpr float kFloorDb = -42.0f, kCeilingDb = 30.0f;
inline float dbUnit(float db) { return (std::clamp(db, kFloorDb, kCeilingDb) - kFloorDb) / (kCeilingDb - kFloorDb); }

using Curve = std::vector<float>;

// Everything a response picture draws for one setting of the parameters. Channel 0 is the left (the mid under
// Mid/Side), 1 the right (the side).
struct Pictures {
    Routing routing = Routing::serial;
    // Each filter alone in each channel: its model's response times its drive's and its level's gain, dB.
    std::array<std::array<Curve, 2>, kFilterCount> filter{};
    // The plug-in in to out in each channel (the circuit, Input, Output and Mix; the limiter aside): dB, and its
    // phase in degrees, wrapped.
    std::array<Curve, 2> total{}, phase{};
    std::array<bool, kFilterCount> on{};          // the filter is switched in
    std::array<bool, kFilterCount> hasResponse{}; // its model has a gain over frequency (the shifter has none)
    std::array<double, kFilterCount> in{};        // how much of it is in the circuit (its On times its lean)
    std::array<bool, 2> drawable{};               // total is the whole story in that channel
    bool parts = false;                           // the two channels differ
    // Where each filter's handle sits: its cutoff (before Spread), and its own curve there.
    std::array<float, kFilterCount> handleHz{}, handleDb{};
    // Where a filter sings on its own (self-oscillation), 0 when it does not.
    std::array<float, kFilterCount> singsHz{};

    int points() const { return static_cast<int>(total[0].size()); }
    float hz(std::size_t i) const { return gridHz(static_cast<int>(i), points()); }
    std::size_t nearest(float x) const {
        return static_cast<std::size_t>(std::lround(std::clamp(x, 0.0f, 1.0f) * static_cast<float>(points() - 1)));
    }

    // The channel a filter is drawn in: the first it plays in.
    int channelOf(int which) const { return sharesChannels(routing) || which == 0 ? 0 : 1; }
};

// Works `out` out for `params` at `filterRate` (the rate the filters run at: the host's times the oversampling),
// through `response`, the formula the engine's filters are measured against (dp/circuit.h).
void fillPictures(Pictures& out, const Params& params, double filterRate, CircuitResponse& response);

// The pictures for a set of parameters as played (or at rest), worked out again only when one of them moved.
class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    // As played while something plays through, else at rest.
    const Pictures& now() { return ctx_.model.sounding() ? get(ctx_.model.playedParams(), now_) : rest(); }
    // At rest: where a handle's ring sits.
    const Pictures& rest() { return get(ctx_.model.restParams(), rest_); }
    // Changes whenever now() would draw something else. Small, so the terms a graph adds to it (a hover's glow, a
    // fraction of one) survive in a float.
    float key() {
        return static_cast<float>(keyOf(ctx_.model.sounding() ? ctx_.model.playedParams() : ctx_.model.restParams()) %
                                  65521ull);
    }

  private:
    struct Cached {
        Pictures p{};
        std::uint64_t key = 0;
        bool valid = false;
    };
    std::uint64_t keyOf(const Params& params) const;
    const Pictures& get(const Params& params, Cached& cached);

    Context& ctx_;
    CircuitResponse response_;
    Cached now_{}, rest_{};
};

// A filter's handle on a response picture: on its own curve at its cutoff. Across moves the cutoff, up and down the
// resonance, each by how far the hand goes (the frequency axis is the cutoff's own range, so across it stays under
// the pointer); its ring sits where the routes play it at rest, its dot where they play it now.
hba::kit::Graph::Handle filterHandle(Context& ctx, std::shared_ptr<Pictured> pictured, int filter);
// Named every 12 dB, or every 24 where the graph is too short for the names.
std::vector<hba::kit::GridLine> dbLines(const hba::kit::Graph& graph);

// The live spectrum (dBFS per band, 20 Hz..20 kHz log in Visuals::kSpectrumBands) read at `hz`.
float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz);
// "1.42 kHz" / "86 Hz".
std::string hzText(double hz);
// The channels' names under a routing: L and R, or M and S.
const char* channelName(Routing routing, int channel);
// The model a filter plays, and what its three controls do there (hba::dsp::FilterInfo).
hba::dsp::FilterInfo modelInfo(const Context& ctx, int filter);

} // namespace dp::ui
