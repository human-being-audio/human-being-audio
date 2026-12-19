// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "theme.h"

#include <hba/kit/graph.h>

#include <numbers>
#include <vector>

namespace xd::ui {
using hba::kit::Graph;

inline constexpr hba::kit::Axis kFrequency{20.0f, 20000.0f, true};
inline constexpr std::array<float, 3> kLinkX{0.25f, 0.50f, 0.75f};

constexpr float heightOf(std::size_t i, float value) { return i == 1 ? 0.54f + 0.46f * value : 0.24f + 0.52f * value; }

template <std::size_t N> auto splitPlot(const Params& p, double rate) {
    std::array<std::array<float, N>, 3> bands{};
    for (std::size_t j = 0; j < N; ++j) {
        const float hz = kFrequency.value(static_cast<float>(j) / static_cast<float>(N - 1));
        const auto levels = splitResponse(hz, p[ParamId::lowSplit], p[ParamId::highSplit], rate);
        for (std::size_t i = 0; i < bands.size(); ++i)
            bands[i][j] = static_cast<float>(levels[i]);
    }
    return bands;
}

// A uniform grid misses the corner of a user point at high Drive. Start on
// eighths of the driven input, including every Draw point. Subdivide only
// where the shaper bends away from a straight line between those samples.
struct TransferPlot {
    struct Vertex {
        double x, y;
    };
    std::vector<Vertex> line;

    void set(const Circuit& circuit);
    double at(double unit) const;
    void draw(visage::Canvas& c, const Graph& graph);
    void miniature(visage::Canvas& c, float x, float y, float w, float h, float thickness, unsigned colour) const;

  private:
    void refine(const CurveShape& shape, Vertex a, Vertex b, int depth);
    visage::GraphData shade_;
};

inline constexpr int kProbePoints = 1025;
inline auto probeInput(int j, int points) {
    const double phase = 2.0 * std::numbers::pi * j / (points - 1);
    return std::array{0.25 * std::sin(phase), 0.18 * std::sin(phase * 5), 0.12 * std::sin(phase * 19)};
}

inline bool isDrawingShape(const Context& ctx) {
    return static_cast<int>(ctx.model.get(ParamId::shape)) == static_cast<int>(Shape::draw);
}

using Harmonics = std::array<float, 32>;
Harmonics sineHarmonics(const Params& p);
void harmonicGraph(Context& ctx, Graph& g);
float pictureKey(const Context& ctx);
void linksGraph(Context& ctx, Graph& graph);
void transferGraph(Context& ctx, Graph& graph, bool compact);
void crossoverGraph(Context& ctx, Graph& graph);
struct BandProbe {
    std::array<float, 513> dry{}, wet{};
    // Extrema that fall between adjacent screen samples, in cycles and linear amplitude.
    struct Peak {
        float phase, base, tip;
    };
    std::vector<Peak> excursions;
    float peak = 0.f;
};
BandProbe probeBand(const Params& p, std::size_t index);
void bandPad(Context& ctx, Graph& graph, std::size_t index);
void probeGraph(Context& ctx, Graph& graph);
} // namespace xd::ui
