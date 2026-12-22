// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBAG96 2D Voronoi Timbre Terrain data model, deterministic offline analyzer,
// Sutherland-Hodgman Voronoi polygon tessellation, and 6 built-in studio soundscapes.
#pragma once

#include "ts/params.h"

#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ts {

inline constexpr std::size_t kMaxCells = 96u;
inline constexpr std::size_t kMaxPolyVerts = 12u;
inline constexpr std::size_t kOverviewPoints = 128u;
// The sample rates a terrain can be recorded at, in Hz.
inline constexpr double kMinSourceRate = 8000.0;
inline constexpr double kMaxSourceRate = 384000.0;

// Precomputed clipped convex Voronoi polygon in [0, 1]^2 for one projection mode.
struct VoronoiPoly {
    float x = 0.5f; // Lloyd-relaxed site X in [0, 1]
    float y = 0.5f; // Lloyd-relaxed site Y in [0, 1]
    std::array<float, kMaxPolyVerts> vx{};
    std::array<float, kMaxPolyVerts> vy{};
    int count = 0;
};

// One acoustic micro-grain cell anchored at a real extrema keyframe inside the source buffer.
struct TerrainCell {
    double centerSample = 0.0;    // exact extrema-anchored center sample in source audio
    double startSample = 0.0;     // safe window start
    double endSample = 0.0;       // safe window end
    float f0Hz = 220.0f;          // YIN fundamental estimate (median-disambiguated)
    float periodSamples = 218.0f; // sampleRate / f0Hz
    float pitchConf = 0.0f;       // 0..1 periodicity confidence
    float brightness = 0.5f;      // 0..1 log spectral centroid
    float texture = 0.5f;         // 0..1 spectral flatness / roughness + flux
    float transientness = 0.0f;   // 0..1 local extrema density / attack flux
    float rms = 0.1f;             // measured cell RMS
    float normGain = 1.0f;        // gain multiplier bringing quiet/loud cells toward target RMS
    float energyNorm = 0.5f;      // 0..1 visual brightness/energy scale
    float timeNorm = 0.5f;        // 0..1 chronological position in source
    std::array<VoronoiPoly, static_cast<std::size_t>(MapMode::count)> maps{};
};

// Audio buffer + analyzed 2D Voronoi Timbre Terrain swapped atomically into the engine via SampleExchange.
struct Terrain {
    std::vector<float> left;
    std::vector<float> right;
    std::vector<float> mono; // precomputed 0.5 * (L + R) for fast WSOLA & YIN
    double sampleRate = 48000.0;
    std::string name{"Glass Choir"};
    SourceKind sourceKind = SourceKind::glassChoir;
    bool isUserSample = false;

    std::array<TerrainCell, kMaxCells> cells{};
    int cellCount = 0;
    float medianF0Hz = 220.0f;
    float globalRms = 0.18f;
    std::array<float, kOverviewPoints> waveOverview{};
    std::uint64_t generation = 0u;

    bool valid() const noexcept HBA_NONBLOCKING {
        return !mono.empty() && left.size() == mono.size() && right.size() == mono.size() && cellCount > 0;
    }
    std::size_t frameCount() const noexcept HBA_NONBLOCKING { return mono.size(); }

    // Finds the nearest Voronoi cell index for a given (x, y) and projection mode.
    int nearestCell(double x, double y, MapMode mode) const noexcept HBA_NONBLOCKING {
        if (cellCount <= 0)
            return 0;
        const auto m = static_cast<std::size_t>(std::clamp<int>(static_cast<int>(mode), 0, 2));
        int best = 0;
        double bestD2 = 1.0e9;
        for (int i = 0; i < cellCount; ++i) {
            const auto& site = cells[static_cast<std::size_t>(i)].maps[m];
            const double dx = x - static_cast<double>(site.x);
            const double dy = y - static_cast<double>(site.y);
            const double d2 = dx * dx + dy * dy;
            if (d2 < bestD2) {
                bestD2 = d2;
                best = i;
            }
        }
        return best;
    }
};

// Deterministically analyzes `terrain.left` & `terrain.right` into up to `kMaxCells` extrema-anchored
// Voronoi cells across all 3 map projections (Timbre, Pitch, Time) with 2-pass Lloyd relaxation
// and exact Sutherland-Hodgman polygon vertices in [0, 1]^2.
void analyzeTerrain(Terrain& terrain, std::uint64_t generation = 1u);

// Synthesizes one of the 6 rich built-in multi-timbral stereo soundscapes and analyzes its Voronoi terrain.
void buildSoundscapeTerrain(SourceKind kind, double sampleRate, Terrain& out, std::uint64_t generation = 1u);

} // namespace ts
