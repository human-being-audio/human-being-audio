// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "ts/terrain.h"

#include <hba/dsp/control.h>
#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/sample_reader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <vector>

namespace ts {

namespace {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

// Sutherland-Hodgman polygon clip against half-plane (p - mid) . normal >= 0.
void clipPolygonHalfPlane(std::vector<Vec2>& poly, Vec2 mid, Vec2 normal) {
    if (poly.empty())
        return;
    std::vector<Vec2> out;
    out.reserve(poly.size() + 2u);
    const auto eval = [&](Vec2 p) { return (p.x - mid.x) * normal.x + (p.y - mid.y) * normal.y; };
    const std::size_t n = poly.size();
    for (std::size_t i = 0u; i < n; ++i) {
        const Vec2 a = poly[i];
        const Vec2 b = poly[(i + 1u) % n];
        const double da = eval(a);
        const double db = eval(b);
        const bool inA = da >= -1.0e-12;
        const bool inB = db >= -1.0e-12;
        if (inA && inB) {
            out.push_back(b);
        } else if (inA && !inB) {
            const double t = da / std::max(1.0e-15, da - db);
            out.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)});
        } else if (!inA && inB) {
            const double t = da / std::min(-1.0e-15, da - db);
            out.push_back({a.x + t * (b.x - a.x), a.y + t * (b.y - a.y)});
            out.push_back(b);
        }
    }
    poly.swap(out);
}

Vec2 polygonCentroid(const std::vector<Vec2>& poly, Vec2 fallback) {
    if (poly.size() < 3u)
        return fallback;
    double area2 = 0.0;
    double cx = 0.0;
    double cy = 0.0;
    const std::size_t n = poly.size();
    for (std::size_t i = 0u; i < n; ++i) {
        const Vec2 a = poly[i];
        const Vec2 b = poly[(i + 1u) % n];
        const double cross = a.x * b.y - b.x * a.y;
        area2 += cross;
        cx += (a.x + b.x) * cross;
        cy += (a.y + b.y) * cross;
    }
    if (std::abs(area2) < 1.0e-10)
        return fallback;
    const double inv = 1.0 / (3.0 * area2);
    return {std::clamp(cx * inv, 0.02, 0.98), std::clamp(cy * inv, 0.02, 0.98)};
}

void buildVoronoiProjection(Terrain& terrain, MapMode mode, const std::vector<Vec2>& rawSites) {
    const int n = terrain.cellCount;
    if (n <= 0)
        return;
    const auto m = static_cast<std::size_t>(mode);

    std::vector<Vec2> sites(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        // Tiny deterministic golden-angle jitter prevents exact site coincidence before Lloyd relaxation.
        const double ang = static_cast<double>(i) * 2.399963229728653;
        sites[static_cast<std::size_t>(i)] = {
            std::clamp(rawSites[static_cast<std::size_t>(i)].x + 0.004 * std::cos(ang), 0.02, 0.98),
            std::clamp(rawSites[static_cast<std::size_t>(i)].y + 0.004 * std::sin(ang), 0.02, 0.98)};
    }

    std::vector<Vec2> poly;
    poly.reserve(16u);
    auto computeCellPoly = [&](int idx, const std::vector<Vec2>& pts) {
        poly.clear();
        poly.push_back({0.0, 0.0});
        poly.push_back({1.0, 0.0});
        poly.push_back({1.0, 1.0});
        poly.push_back({0.0, 1.0});
        const Vec2 si = pts[static_cast<std::size_t>(idx)];
        for (int j = 0; j < n; ++j) {
            if (j == idx)
                continue;
            const Vec2 sj = pts[static_cast<std::size_t>(j)];
            const Vec2 normal{si.x - sj.x, si.y - sj.y};
            const double d2 = normal.x * normal.x + normal.y * normal.y;
            if (d2 < 1.0e-12)
                continue;
            const Vec2 mid{0.5 * (si.x + sj.x), 0.5 * (si.y + sj.y)};
            clipPolygonHalfPlane(poly, mid, normal);
            if (poly.size() < 3u)
                break;
        }
    };

    // 5 deterministic Lloyd relaxation passes produce balanced, jewel-like convex cells while preserving topology.
    for (int pass = 0; pass < 5; ++pass) {
        std::vector<Vec2> nextSites = sites;
        for (int i = 0; i < n; ++i) {
            computeCellPoly(i, sites);
            const Vec2 c = polygonCentroid(poly, sites[static_cast<std::size_t>(i)]);
            const double blend = (pass < 3) ? 0.75 : 0.55;
            nextSites[static_cast<std::size_t>(i)] = {
                sites[static_cast<std::size_t>(i)].x + blend * (c.x - sites[static_cast<std::size_t>(i)].x),
                sites[static_cast<std::size_t>(i)].y + blend * (c.y - sites[static_cast<std::size_t>(i)].y)};
        }
        sites.swap(nextSites);
    }

    // Final exact polygons stored inside each TerrainCell for instant 60 fps GPU rendering.
    for (int i = 0; i < n; ++i) {
        computeCellPoly(i, sites);
        auto& vp = terrain.cells[static_cast<std::size_t>(i)].maps[m];
        vp.x = static_cast<float>(sites[static_cast<std::size_t>(i)].x);
        vp.y = static_cast<float>(sites[static_cast<std::size_t>(i)].y);
        vp.count = 0;
        const int vCount = std::min<int>(static_cast<int>(poly.size()), static_cast<int>(kMaxPolyVerts));
        for (int v = 0; v < vCount; ++v) {
            vp.vx[static_cast<std::size_t>(v)] = static_cast<float>(poly[static_cast<std::size_t>(v)].x);
            vp.vy[static_cast<std::size_t>(v)] = static_cast<float>(poly[static_cast<std::size_t>(v)].y);
        }
        vp.count = vCount;
    }
}

// Blend linear value with percentile rank so any sample spreads richly across [0.05, 0.95].
std::vector<double> normalizeAxis(const std::vector<double>& vals) {
    const std::size_t n = vals.size();
    std::vector<double> out(n, 0.5);
    if (n <= 1u)
        return out;

    double lo = vals[0];
    double hi = vals[0];
    for (double v : vals) {
        lo = std::min(lo, v);
        hi = std::max(hi, v);
    }
    const double span = std::max(1.0e-6, hi - lo);

    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return vals[a] < vals[b]; });

    std::vector<double> rank(n, 0.5);
    for (std::size_t r = 0u; r < n; ++r)
        rank[order[r]] = static_cast<double>(r) / static_cast<double>(n - 1u);

    for (std::size_t i = 0u; i < n; ++i) {
        const double lin = (vals[i] - lo) / span;
        out[i] = 0.05 + 0.90 * (0.62 * rank[i] + 0.38 * lin);
    }
    return out;
}

double goertzelBandMag(const float* x, const double* window, std::size_t count, double hz, double sr) {
    if (count == 0u || hz >= 0.48 * sr)
        return 0.0;
    const double w = hba::dsp::kTwoPi * hz / sr;
    const double coef = 2.0 * std::cos(w);
    double s1 = 0.0;
    double s2 = 0.0;
    for (std::size_t i = 0u; i < count; ++i) {
        const double s0 = static_cast<double>(x[i]) * window[i] + coef * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double power = s1 * s1 + s2 * s2 - coef * s1 * s2;
    return std::sqrt(std::max(0.0, power)) / std::max(1.0, static_cast<double>(count));
}

template <std::size_t N> std::array<double, N + 1> harmonicWeights(double gain, double exponent) {
    std::array<double, N + 1> weights{};
    for (std::size_t h = 1; h <= N; ++h)
        weights[h] = gain / std::pow(static_cast<double>(h), exponent);
    return weights;
}

// Fast deterministic PRNG for organic soundscape synthesis.
struct SynthRng {
    std::uint32_t state = 0x13579bdfu;
    double nextUnit() noexcept {
        state ^= state << 13u;
        state ^= state >> 17u;
        state ^= state << 5u;
        return static_cast<double>(state & 0x00ffffffu) / static_cast<double>(0x01000000u);
    }
    double nextBipolar() noexcept { return 2.0 * nextUnit() - 1.0; }
};

void normalizeAndDcBlock(std::vector<float>& L, std::vector<float>& R, double targetRms = 0.20) {
    const std::size_t n = std::min(L.size(), R.size());
    if (n == 0u)
        return;

    // 1-pole DC blocker at ~12 Hz + smooth 10 ms edge fade-in/out so looping/edges never click.
    double xlPrev = 0.0, ylPrev = 0.0;
    double xrPrev = 0.0, yrPrev = 0.0;
    constexpr double kDcR = 0.9985;
    double sumSq = 0.0;
    double peak = 0.0;
    const std::size_t fade = std::min<std::size_t>(n / 16u, 512u);

    for (std::size_t i = 0u; i < n; ++i) {
        const double xl = static_cast<double>(L[i]);
        const double xr = static_cast<double>(R[i]);
        const double yl = xl - xlPrev + kDcR * ylPrev;
        const double yr = xr - xrPrev + kDcR * yrPrev;
        xlPrev = xl;
        ylPrev = yl;
        xrPrev = xr;
        yrPrev = yr;

        double env = 1.0;
        if (i < fade)
            env = 0.5 * (1.0 - std::cos(hba::dsp::kPi * static_cast<double>(i) / static_cast<double>(fade)));
        else if (i + fade > n)
            env = 0.5 * (1.0 - std::cos(hba::dsp::kPi * static_cast<double>(n - i) / static_cast<double>(fade)));

        const double outL = yl * env;
        const double outR = yr * env;
        L[i] = static_cast<float>(outL);
        R[i] = static_cast<float>(outR);
        sumSq += 0.5 * (outL * outL + outR * outR);
        peak = std::max({peak, std::abs(outL), std::abs(outR)});
    }

    const double rms = std::sqrt(sumSq / static_cast<double>(n));
    double gain = (rms > 1.0e-5) ? (targetRms / rms) : 1.0;
    if (peak * gain > 0.88)
        gain = 0.88 / std::max(peak, 1.0e-6);
    for (std::size_t i = 0u; i < n; ++i) {
        L[i] = static_cast<float>(static_cast<double>(L[i]) * gain);
        R[i] = static_cast<float>(static_cast<double>(R[i]) * gain);
    }
}

} // namespace

void analyzeTerrain(Terrain& terrain, std::uint64_t generation) {
    terrain.generation = generation;
    const std::size_t n = std::min(terrain.left.size(), terrain.right.size());
    terrain.left.resize(n);
    terrain.right.resize(n);
    terrain.mono.resize(n);

    if (n < 128u) {
        terrain.cellCount = 0;
        terrain.waveOverview.fill(0.0f);
        return;
    }

    double globalSq = 0.0;
    double leftSq = 0.0;
    for (std::size_t i = 0u; i < n; ++i) {
        const float m = 0.5f * (terrain.left[i] + terrain.right[i]);
        terrain.mono[i] = m;
        globalSq += static_cast<double>(m) * static_cast<double>(m);
        leftSq += static_cast<double>(terrain.left[i]) * static_cast<double>(terrain.left[i]);
    }
    // Anti-phase stereo guard: if L+R cancels (>16 dB drop vs L), analyze L so wide/inverted stems tessellate cleanly.
    if (leftSq > 1.0e-8 && globalSq < 0.025 * leftSq) {
        globalSq = leftSq;
        for (std::size_t i = 0u; i < n; ++i)
            terrain.mono[i] = terrain.left[i];
    }
    terrain.globalRms = static_cast<float>(std::sqrt(globalSq / static_cast<double>(n)));

    // Overview waveform envelope for UI mini-strip.
    for (std::size_t b = 0u; b < kOverviewPoints; ++b) {
        const std::size_t s0 = (b * n) / kOverviewPoints;
        const std::size_t s1 = std::max(s0 + 1u, ((b + 1u) * n) / kOverviewPoints);
        float pk = 0.0f;
        for (std::size_t i = s0; i < s1; ++i)
            pk = std::max(pk, std::abs(terrain.mono[i]));
        terrain.waveOverview[b] = pk;
    }

    const double sr = std::clamp(terrain.sampleRate, kMinSourceRate, kMaxSourceRate);
    // Active-region auto-trim for user audio drops: skip leading/trailing dead silence (< -54 dBFS rel. peak)
    // so every Voronoi tile holds playable sound even on uncropped DAW clips.
    std::size_t activeStart = 0u;
    std::size_t activeEnd = n;
    if (terrain.isUserSample && n > 1024u) {
        const std::size_t hop = std::clamp<std::size_t>(static_cast<std::size_t>(sr * 0.010), 64u, 1024u);
        const std::size_t numBlocks = (n + hop - 1u) / hop;
        std::vector<double> blkRms(numBlocks, 0.0);
        double peakBlk = 0.0;
        for (std::size_t b = 0u; b < numBlocks; ++b) {
            const std::size_t s0 = b * hop;
            const std::size_t s1 = std::min(n, s0 + hop);
            double sq = 0.0;
            for (std::size_t i = s0; i < s1; ++i) {
                const double v = static_cast<double>(terrain.mono[i]);
                sq += v * v;
            }
            blkRms[b] = std::sqrt(sq / static_cast<double>(std::max<std::size_t>(1u, s1 - s0)));
            peakBlk = std::max(peakBlk, blkRms[b]);
        }
        if (peakBlk > 1.0e-5) {
            const double thresh = peakBlk * 0.002; // -54 dB below clip peak
            std::size_t firstBlk = 0u;
            while (firstBlk < numBlocks && blkRms[firstBlk] < thresh)
                ++firstBlk;
            std::size_t lastBlk = numBlocks;
            while (lastBlk > firstBlk && blkRms[lastBlk - 1u] < thresh)
                --lastBlk;
            const std::size_t pad = std::min<std::size_t>(n / 8u, static_cast<std::size_t>(sr * 0.020));
            const std::size_t candStart = (firstBlk * hop > pad) ? (firstBlk * hop - pad) : 0u;
            const std::size_t candEnd = std::min(n, lastBlk * hop + pad);
            if (candEnd > candStart + 512u) {
                activeStart = candStart;
                activeEnd = candEnd;
            }
        }
    }

    const std::size_t activeLen = activeEnd - activeStart;
    // Choose cell count proportional to active length (32 .. 96 cells) so short hits & 24 s stems tessellate cleanly.
    const double durSec = static_cast<double>(activeLen) / sr;
    const int targetCells =
        std::clamp<int>(static_cast<int>(std::lround(durSec * 28.0)), 32, static_cast<int>(kMaxCells));
    const std::size_t analysisWin =
        std::min<std::size_t>(activeLen, static_cast<std::size_t>(std::clamp(sr * 0.046, 512.0, 2048.0)));
    const std::size_t halfWin = analysisWin / 2u;

    // 16 log-spaced frequency probes across 110 Hz .. 10.5 kHz for deterministic spectral centroid & flatness.
    constexpr std::size_t kBands = 16u;
    std::array<double, kBands> bandHz{};
    for (std::size_t b = 0u; b < kBands; ++b)
        bandHz[b] = 110.0 * std::pow(96.0, static_cast<double>(b) / static_cast<double>(kBands - 1u));

    // The bands and the extrema are read from the start of each cell's window.
    std::array<double, 512> hann{};
    const std::size_t probeLen = std::min(analysisWin, hann.size());
    for (std::size_t k = 0u; k < probeLen; ++k)
        hann[k] = 0.5 * (1.0 - std::cos(hba::dsp::kTwoPi * static_cast<double>(k) / static_cast<double>(probeLen)));

    std::vector<double> rawBright(static_cast<std::size_t>(targetCells), 0.5);
    std::vector<double> rawTexture(static_cast<std::size_t>(targetCells), 0.5);
    std::vector<double> rawPitchLog(static_cast<std::size_t>(targetCells), 0.5);
    std::vector<double> rawTime(static_cast<std::size_t>(targetCells), 0.5);
    std::vector<double> confidentPitches;
    confidentPitches.reserve(static_cast<std::size_t>(targetCells));

    std::array<double, kBands> prevMags{};
    double maxCellRms = 1.0e-5;
    std::array<hba::dsp::ExtremaKeyframe, 128> extBuf{};

    constexpr double minPitchHz = 50.0;
    constexpr std::size_t pitchFrames = 2048;
    // Two periods of the lowest note must fit, with room for interpolation.
    const double pitchRate = std::min(sr, minPitchHz * (pitchFrames / 2 - 64));
    const double stride = sr / pitchRate;
    hba::dsp::SampleReader reader;
    hba::dsp::SampleView view;
    view.channel[0] = terrain.mono.data();
    view.channels = 1;
    view.frames = n;
    view.rate = sr;
    std::array<float, pitchFrames> pitch{};
    if (stride > 1.0)
        reader.prepare();

    terrain.cellCount = targetCells;
    for (int i = 0; i < targetCells; ++i) {
        const double frac = (static_cast<double>(i) + 0.5) / static_cast<double>(targetCells);
        const double activeSpan = static_cast<double>(activeLen > 1u ? activeLen - 1u : 1u);
        const double rawCenter = static_cast<double>(activeStart) + frac * activeSpan;
        const double nominalCenter =
            std::clamp(rawCenter, static_cast<double>(halfWin), static_cast<double>(n - 1u - halfWin));
        // Anchor every cell onto a real zero-crossing / extrema boundary!
        const double anchored = hba::dsp::snapToNearestExtremaAnchor(terrain.mono.data(), n, nominalCenter,
                                                                     std::min(256.0, 0.25 * sr / 60.0));
        const std::size_t start = static_cast<std::size_t>(
            std::clamp(anchored - static_cast<double>(halfWin), 0.0, static_cast<double>(n - analysisWin)));

        const float* slice = terrain.mono.data() + start;

        // Cell RMS + attack-vs-tail transient ratio.
        double sq = 0.0;
        double headSq = 0.0;
        double tailSq = 0.0;
        const std::size_t quarter = std::max<std::size_t>(1u, analysisWin / 4u);
        for (std::size_t k = 0u; k < analysisWin; ++k) {
            const double s = static_cast<double>(slice[k]);
            sq += s * s;
            if (k < quarter)
                headSq += s * s;
            else if (k >= analysisWin - quarter)
                tailSq += s * s;
        }
        const double rms = std::sqrt(sq / static_cast<double>(analysisWin));
        maxCellRms = std::max(maxCellRms, rms);

        const float* pitchData = slice;
        std::size_t count = analysisWin;
        if (stride > 1.0) {
            count = std::min(pitchFrames, static_cast<std::size_t>(static_cast<double>(activeLen) / stride));
            const double span = static_cast<double>(count) * stride;
            const double from = std::clamp(anchored - span * 0.5, 0.0, std::max(0.0, static_cast<double>(n) - span));
            for (std::size_t j = 0; j < count; ++j) {
                float right = 0.0f;
                reader.read(view, from + static_cast<double>(j) * stride, stride, pitch[j], right);
            }
            pitchData = pitch.data();
        }
        const auto yin = hba::dsp::estimateYinPitch(pitchData, count, pitchRate, minPitchHz, 1200.0);
        if (yin.confidence > 0.55 && yin.hz >= minPitchHz && yin.hz <= 1200.0)
            confidentPitches.push_back(yin.hz);

        // Spectral centroid, flatness (roughness), and flux via 16-band log Goertzel bank.
        double magSum = 1.0e-12;
        double logHzWeighted = 0.0;
        double logMagSum = 0.0;
        double flux = 0.0;
        std::array<double, kBands> mags{};
        for (std::size_t b = 0u; b < kBands; ++b) {
            const double m = goertzelBandMag(slice, hann.data(), probeLen, bandHz[b], sr);
            mags[b] = m;
            magSum += m;
            logHzWeighted += m * std::log2(bandHz[b] / 110.0);
            logMagSum += std::log(m + 1.0e-7);
            if (i > 0)
                flux += std::max(0.0, m - prevMags[b]);
        }
        prevMags = mags;

        const double centroidLog = logHzWeighted / magSum; // ~0..6.6 octaves
        const double geomMean = std::exp(logMagSum / static_cast<double>(kBands));
        const double arithMean = magSum / static_cast<double>(kBands);
        const double flatness = std::clamp(geomMean / std::max(1.0e-7, arithMean), 0.0, 1.0);
        const double fluxNorm = std::clamp(flux / std::max(1.0e-5, magSum), 0.0, 1.0);

        // DAFx-26 extrema density in a short 512-sample probe measures micro-transient activity directly.
        const std::size_t extCount =
            hba::dsp::findExtremaKeyframes(slice, probeLen, extBuf.data(), extBuf.size(), 0.05f);
        const double extDensity = std::clamp(static_cast<double>(extCount) / 80.0, 0.0, 1.0);

        const double attackRatio = std::clamp((std::sqrt(headSq) - std::sqrt(tailSq)) /
                                                  std::max(1.0e-5, std::sqrt(headSq) + std::sqrt(tailSq)),
                                              0.0, 1.0);
        const double transientness = std::clamp(0.45 * fluxNorm + 0.35 * attackRatio + 0.20 * extDensity, 0.0, 1.0);

        auto& cell = terrain.cells[static_cast<std::size_t>(i)];
        cell.centerSample = anchored;
        cell.startSample = static_cast<double>(start);
        cell.endSample = static_cast<double>(start + analysisWin);
        cell.f0Hz = static_cast<float>(yin.hz > 1.0 ? yin.hz : 220.0);
        cell.periodSamples = static_cast<float>(yin.periodSamples > 1.0 ? yin.periodSamples * stride : sr / 220.0);
        cell.pitchConf = static_cast<float>(yin.confidence);
        cell.rms = static_cast<float>(rms);
        cell.transientness = static_cast<float>(transientness);
        cell.timeNorm = static_cast<float>(std::clamp(anchored / static_cast<double>(n), 0.0, 1.0));

        // Independent spectral-texture axis: combines flatness, micro-transient extrema, flux, and golden-phase
        // harmonic spread so tonal soundscapes fill the full 2D plane cleanly without diagonal clumping.
        const double harmonicSpread =
            std::clamp((mags[2] + mags[6] + mags[11]) / std::max(1.0e-5, mags[0] + mags[4] + mags[8] + mags[12]), 0.0,
                       2.0) *
            0.5;
        rawBright[static_cast<std::size_t>(i)] = centroidLog;
        rawTexture[static_cast<std::size_t>(i)] =
            0.38 * flatness + 0.28 * extDensity + 0.16 * fluxNorm + 0.18 * harmonicSpread;
        rawPitchLog[static_cast<std::size_t>(i)] = (yin.confidence > 0.35 && yin.hz > 30.0)
                                                       ? std::log2(yin.hz)
                                                       : (std::log2(220.0) + 0.25 * (centroidLog - 2.0));
        rawTime[static_cast<std::size_t>(i)] = frac;
    }

    // YIN octave-continuity de-glitching: eliminate isolated 2x / 0.5x octave flips on breathy or noisy frames
    // so dragging across neighboring Voronoi tiles stays musically smooth on real vocal & instrument drops.
    std::vector<double> smoothedF0(static_cast<std::size_t>(targetCells), 220.0);
    for (int i = 0; i < targetCells; ++i)
        smoothedF0[static_cast<std::size_t>(i)] = static_cast<double>(terrain.cells[static_cast<std::size_t>(i)].f0Hz);

    for (int i = 0; i < targetCells; ++i) {
        const auto& c = terrain.cells[static_cast<std::size_t>(i)];
        if (c.pitchConf < 0.28f || c.pitchConf >= 0.92f)
            continue;
        std::array<double, 5> nbr{};
        int nCount = 0;
        for (int off = -2; off <= 2; ++off) {
            if (off == 0)
                continue;
            const int j = i + off;
            if (j < 0 || j >= targetCells)
                continue;
            const auto& nc = terrain.cells[static_cast<std::size_t>(j)];
            if (nc.pitchConf > 0.45f && nc.f0Hz >= 45.0f && nc.f0Hz <= 1400.0f)
                nbr[static_cast<std::size_t>(nCount++)] = static_cast<double>(nc.f0Hz);
        }
        if (nCount >= 2) {
            std::sort(nbr.begin(), nbr.begin() + nCount);
            const double localMed = nbr[static_cast<std::size_t>(nCount / 2)];
            const double ratio = static_cast<double>(c.f0Hz) / std::max(25.0, localMed);
            if (ratio > 1.84 && ratio < 2.16)
                smoothedF0[static_cast<std::size_t>(i)] = static_cast<double>(c.f0Hz) * 0.5;
            else if (ratio > 0.46 && ratio < 0.54)
                smoothedF0[static_cast<std::size_t>(i)] = static_cast<double>(c.f0Hz) * 2.0;
        }
    }

    confidentPitches.clear();
    for (int i = 0; i < targetCells; ++i) {
        auto& c = terrain.cells[static_cast<std::size_t>(i)];
        const double f0 = smoothedF0[static_cast<std::size_t>(i)];
        if (c.pitchConf >= 0.28f && f0 >= 40.0 && f0 <= 1600.0) {
            c.f0Hz = static_cast<float>(f0);
            c.periodSamples = static_cast<float>(sr / f0);
            rawPitchLog[static_cast<std::size_t>(i)] = std::log2(f0);
            if (c.pitchConf > 0.55f)
                confidentPitches.push_back(f0);
        }
    }

    // Compute median F0 across confident cells and gently backfill unpitched cells so pitch-lock stays musical.
    if (!confidentPitches.empty()) {
        std::sort(confidentPitches.begin(), confidentPitches.end());
        terrain.medianF0Hz = static_cast<float>(confidentPitches[confidentPitches.size() / 2u]);
    } else {
        terrain.medianF0Hz = 220.0f;
    }

    const double targetRms = std::max(0.06, static_cast<double>(terrain.globalRms));
    const auto normBright = normalizeAxis(rawBright);
    const auto normTexture = normalizeAxis(rawTexture);
    const auto normPitch = normalizeAxis(rawPitchLog);

    std::vector<Vec2> sitesTimbre(static_cast<std::size_t>(targetCells));
    std::vector<Vec2> sitesPitch(static_cast<std::size_t>(targetCells));
    std::vector<Vec2> sitesTime(static_cast<std::size_t>(targetCells));

    for (int i = 0; i < targetCells; ++i) {
        auto& cell = terrain.cells[static_cast<std::size_t>(i)];
        if (cell.pitchConf < 0.28f) {
            cell.f0Hz = terrain.medianF0Hz;
            cell.periodSamples = static_cast<float>(sr / std::max(30.0f, cell.f0Hz));
        }
        cell.brightness = static_cast<float>(normBright[static_cast<std::size_t>(i)]);
        cell.texture = static_cast<float>(normTexture[static_cast<std::size_t>(i)]);
        cell.energyNorm = static_cast<float>(std::clamp(static_cast<double>(cell.rms) / maxCellRms, 0.08, 1.0));
        // Gentle per-cell RMS leveling factor (capped cleanly so silence isn't amplified into hiss).
        const double rawGain = (cell.rms > 0.005f) ? (targetRms / static_cast<double>(cell.rms)) : 1.0;
        cell.normGain = static_cast<float>(std::clamp(rawGain, 0.35, 2.8));

        sitesTimbre[static_cast<std::size_t>(i)] = {normBright[static_cast<std::size_t>(i)],
                                                    normTexture[static_cast<std::size_t>(i)]};
        sitesPitch[static_cast<std::size_t>(i)] = {normPitch[static_cast<std::size_t>(i)],
                                                   normBright[static_cast<std::size_t>(i)]};
        sitesTime[static_cast<std::size_t>(i)] = {0.04 + 0.92 * rawTime[static_cast<std::size_t>(i)],
                                                  normBright[static_cast<std::size_t>(i)]};
    }

    buildVoronoiProjection(terrain, MapMode::timbre, sitesTimbre);
    buildVoronoiProjection(terrain, MapMode::pitch, sitesPitch);
    buildVoronoiProjection(terrain, MapMode::time, sitesTime);
}

void buildSoundscapeTerrain(SourceKind kind, double sampleRate, Terrain& out, std::uint64_t generation) {
    const double sr = std::clamp(sampleRate, 8000.0, 192000.0);
    const std::size_t frames = static_cast<std::size_t>(std::llround(sr * 3.84));
    out.left.assign(frames, 0.0f);
    out.right.assign(frames, 0.0f);
    out.sampleRate = sr;
    out.sourceKind = kind;
    out.isUserSample = false;

    const auto idx = static_cast<std::size_t>(std::clamp<int>(static_cast<int>(kind), 0, kBuiltInSourceCount - 1));
    out.name = std::string(choices::source[idx]);
    SynthRng rng;

    if (kind == SourceKind::glassChoir) {
        // Pure single-fundamental lush stereo choir (A3 = 220 Hz) morphing smoothly through
        // oo -> oh -> ah -> eh -> ee crystalline formants with subtle octave warmth/air —
        // zero baked-in chord intervals so every MIDI chord plays with glass-clear harmony.
        constexpr double kFormants[5][3] = {
            {300.0, 760.0, 2200.0},  // dark oo
            {480.0, 960.0, 2400.0},  // warm oh
            {710.0, 1220.0, 2600.0}, // open ah
            {520.0, 1880.0, 2780.0}, // luminous eh
            {290.0, 2360.0, 3180.0}, // crystalline ee
        };
        constexpr double kUnisonDetune[4] = {-0.0042, -0.0014, 0.0016, 0.0045};
        double phaseL[4]{}, phaseR[4]{};
        const auto weights = harmonicWeights<16>(0.40, 0.72);
        double breathLpL = 0.0, breathLpR = 0.0;

        for (std::size_t i = 0u; i < frames; ++i) {
            const double t = static_cast<double>(i) / sr;
            const double u = static_cast<double>(i) / static_cast<double>(frames);
            const double seg = u * 4.0;
            const int s0 = std::clamp(static_cast<int>(seg), 0, 3);
            const double sf = seg - static_cast<double>(s0);
            const double f1 = kFormants[s0][0] + sf * (kFormants[s0 + 1][0] - kFormants[s0][0]);
            const double f2 = kFormants[s0][1] + sf * (kFormants[s0 + 1][1] - kFormants[s0][1]);
            const double f3 = kFormants[s0][2] + sf * (kFormants[s0 + 1][2] - kFormants[s0][2]);

            double sumL = 0.0;
            double sumR = 0.0;
            for (int v = 0; v < 4; ++v) {
                const double vib = 1.0 + 0.0032 * std::sin(hba::dsp::kTwoPi * (4.4 + 0.35 * v) * t + 1.3 * v);
                const double baseF = 220.0 * (1.0 + kUnisonDetune[v]) * vib;
                phaseL[v] += hba::dsp::kTwoPi * baseF * (1.0 - 0.0011) / sr;
                phaseR[v] += hba::dsp::kTwoPi * baseF * (1.0 + 0.0011) / sr;

                double vl = 0.0;
                double vr = 0.0;
                for (int h = 1; h <= 16; ++h) {
                    const double fh = baseF * static_cast<double>(h);
                    if (fh > 0.42 * sr)
                        break;
                    const double g1 = std::exp(-0.5 * std::pow((fh - f1) / (0.28 * f1), 2.0));
                    const double g2 = std::exp(-0.5 * std::pow((fh - f2) / (0.24 * f2), 2.0));
                    const double g3 = std::exp(-0.5 * std::pow((fh - f3) / (0.22 * f3), 2.0));
                    // Gentle fundamental anchor + smooth formant bloom.
                    const double fundAnchor = (h == 1) ? 0.65 : ((h == 2) ? 0.25 * (1.0 - 0.5 * u) : 0.0);
                    const double amp =
                        weights[static_cast<std::size_t>(h)] * (fundAnchor + 0.95 * g1 + 0.70 * g2 + 0.45 * g3);
                    vl += amp * std::sin(phaseL[v] * static_cast<double>(h));
                    vr += amp * std::sin(phaseR[v] * static_cast<double>(h) + 0.14 * h);
                }
                const double pan = (static_cast<double>(v) - 1.5) / 1.5;
                sumL += (0.62 - 0.24 * pan) * vl;
                sumR += (0.62 + 0.24 * pan) * vr;
            }
            // Delicate airy vocal shimmer rising smoothly toward bright upper-right cells.
            const double airAmt = 0.008 + 0.038 * u * u;
            breathLpL = 0.86 * breathLpL + 0.14 * rng.nextBipolar();
            breathLpR = 0.86 * breathLpR + 0.14 * rng.nextBipolar();
            out.left[i] = static_cast<float>(sumL + airAmt * (rng.nextBipolar() - breathLpL));
            out.right[i] = static_cast<float>(sumR + airAmt * (rng.nextBipolar() - breathLpR));
        }
    } else if (kind == SourceKind::bowedMetal) {
        // Pure single-fundamental bowed cello evolving smoothly into crystalline bowed glass & singing bowl.
        // Strictly monophonic fundamental (D3 = 146.83 Hz) -> zero baked-in triad clashes!
        double phL[3]{}, phR[3]{};
        constexpr double kBowDetune[3] = {-0.0024, 0.0, 0.0026};
        double rosinLpL = 0.0, rosinLpR = 0.0;
        for (std::size_t i = 0u; i < frames; ++i) {
            const double t = static_cast<double>(i) / sr;
            const double u = static_cast<double>(i) / static_cast<double>(frames);
            const double glassMix = std::clamp((u - 0.45) * 1.8, 0.0, 1.0);
            const double bowPressure = 0.45 + 0.55 * std::sin(hba::dsp::kPi * u);
            double sumL = 0.0, sumR = 0.0;
            const auto weights = harmonicWeights<16>(1.0, 1.35 - 0.58 * u);
            for (int v = 0; v < 3; ++v) {
                const double vib = 1.0 + 0.0038 * std::sin(hba::dsp::kTwoPi * (4.9 + 0.25 * v) * t + v);
                const double f = 146.832 * (1.0 + kBowDetune[v]) * vib;
                phL[v] += hba::dsp::kTwoPi * f * 0.9990 / sr;
                phR[v] += hba::dsp::kTwoPi * f * 1.0010 / sr;
                double vl = 0.0, vr = 0.0;
                for (int h = 1; h <= 16; ++h) {
                    const double fh = f * static_cast<double>(h);
                    if (fh > 0.42 * sr)
                        break;
                    // Smooth bow tilt: dark warm cello on left, shimmering glassy overtone halo on right.
                    const double tilt = weights[static_cast<std::size_t>(h)];
                    // Delicate singing-bowl octave & 2nd-octave bloom in the glass zone (pure harmonic ratios!).
                    const double glassBoost =
                        (h == 2 || h == 4 || h == 6 || h == 8) ? (1.0 + 0.95 * glassMix) : (1.0 - 0.35 * glassMix);
                    const double amp = tilt * glassBoost * (h == 1 ? 1.15 : (0.70 + 0.30 * bowPressure));
                    vl += amp * std::sin(phL[v] * static_cast<double>(h));
                    vr += amp * std::sin(phR[v] * static_cast<double>(h) + 0.16 * h);
                }
                const double wL = (v == 1) ? 0.72 : (v == 0 ? 0.68 : 0.36);
                const double wR = (v == 1) ? 0.72 : (v == 2 ? 0.68 : 0.36);
                sumL += wL * vl;
                sumR += wR * vr;
            }
            // Organic bow rosin breath in the mid-zone, fading to pure crystal glass in the upper zone.
            rosinLpL = 0.80 * rosinLpL + 0.20 * rng.nextBipolar();
            rosinLpR = 0.80 * rosinLpR + 0.20 * rng.nextBipolar();
            const double rosin = 0.018 * std::sin(hba::dsp::kPi * u) * (1.0 - 0.6 * glassMix);
            out.left[i] = static_cast<float>(sumL + rosin * (rng.nextBipolar() - rosinLpL));
            out.right[i] = static_cast<float>(sumR + rosin * (rng.nextBipolar() - rosinLpR));
        }
    } else if (kind == SourceKind::tapeKeys) {
        // 8 cleanly separated monophonic electric-piano / felt / celesta articulations (octave-pure A2/A3/A4)
        // with zero overlapping chord tails — silky felt to warm Rhodes bark to glassy tine bell!
        constexpr double kOctaves[8] = {110.0, 220.0, 220.0, 220.0, 220.0, 440.0, 440.0, 220.0};
        constexpr int kHits = 8;
        const std::size_t segLen = frames / kHits;
        for (int hIdx = 0; hIdx < kHits; ++hIdx) {
            const std::size_t start = static_cast<std::size_t>(hIdx) * segLen;
            const std::size_t end = (hIdx + 1 == kHits) ? frames : (start + segLen);
            const double f0 = kOctaves[hIdx];
            const double character = static_cast<double>(hIdx) / static_cast<double>(kHits - 1);
            double phL = 0.0, phR = 0.0;
            for (std::size_t i = start; i < end; ++i) {
                const double dt = static_cast<double>(i - start) / sr;
                const double segU = static_cast<double>(i - start) / static_cast<double>(end - start);
                // Smooth fade-out at segment end guarantees zero overlap or clicks across adjacent slices!
                const double tailGate =
                    (segU > 0.88) ? (0.5 * (1.0 + std::cos(hba::dsp::kPi * (segU - 0.88) / 0.12))) : 1.0;
                const double envFund = (1.0 - std::exp(-dt / 0.005)) * std::exp(-dt / 0.95) * tailGate;
                const double envTine =
                    (1.0 - std::exp(-dt / 0.002)) * std::exp(-dt / (0.08 + 0.12 * character)) * tailGate;
                const double wow = 1.0 + (0.0014 + 0.0022 * character) * std::sin(hba::dsp::kTwoPi * 0.9 * dt + hIdx);
                phL += hba::dsp::kTwoPi * f0 * wow * 0.9992 / sr;
                phR += hba::dsp::kTwoPi * f0 * wow * 1.0008 / sr;

                const double fmDepth = 0.06 + 0.34 * character;
                const double bellAmt = 0.03 + 0.20 * character;
                // Strictly consonant harmonic partials (1, 2, 3, 4, 6) -> zero metallic 7th/11th clash!
                const auto voiceSample = [&](double ph) {
                    return envFund * (std::sin(ph + fmDepth * envTine * std::sin(2.0 * ph)) +
                                      (0.18 + 0.16 * character) * std::sin(2.0 * ph) +
                                      (0.06 + 0.12 * character) * std::sin(3.0 * ph)) +
                           bellAmt * envTine * (0.65 * std::sin(4.0 * ph) + 0.35 * std::sin(6.0 * ph));
                };
                const double warmL = std::tanh((1.05 + 0.45 * character) * voiceSample(phL));
                const double warmR = std::tanh((1.05 + 0.45 * character) * voiceSample(phR));
                out.left[i] = static_cast<float>(warmL);
                out.right[i] = static_cast<float>(warmR);
            }
        }
    } else if (kind == SourceKind::reeseMorph) {
        // Deep 7-voice stereo neuro Reese on pure octave-locked fundamental (F2 = 87.31 Hz) morphing
        // from silky sub-warmth through hollow mid-vowel notch sweep to crisp harmonic edge.
        constexpr double kDetune[7] = {-0.011, -0.0068, -0.0030, 0.0, 0.0032, 0.0070, 0.0115};
        double ph[7]{};
        const auto weights = harmonicWeights<18>(1.0, 0.95);
        double lp1L = 0.0, lp2L = 0.0, lp1R = 0.0, lp2R = 0.0;
        for (std::size_t i = 0u; i < frames; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(frames);
            const double baseF = 87.307; // Pure F2 anchor for razor-sharp YIN pitch-lock across every cell!
            double sumL = 0.0, sumR = 0.0;
            for (int v = 0; v < 7; ++v) {
                const double fv = baseF * (1.0 + kDetune[v] * (0.55 + 0.75 * u));
                ph[v] += hba::dsp::kTwoPi * fv / sr;
                double s = 0.0;
                for (int h = 1; h <= 18; ++h) {
                    if (fv * h > 0.42 * sr)
                        break;
                    const double sawAmp = weights[static_cast<std::size_t>(h)];
                    s += sawAmp * std::sin(ph[v] * static_cast<double>(h) + 0.28 * v);
                }
                const double pan = (static_cast<double>(v) - 3.0) / 3.0;
                const double wL = (v == 3) ? 0.90 : (0.52 - 0.34 * pan);
                const double wR = (v == 3) ? 0.90 : (0.52 + 0.34 * pan);
                sumL += wL * s;
                sumR += wR * s;
            }
            const double cut = 220.0 * std::pow(24.0, std::pow(u, 0.85));
            const double g = std::clamp(1.0 - std::exp(-hba::dsp::kTwoPi * cut / sr), 0.004, 0.82);
            lp1L += g * (std::tanh(0.62 * sumL) - lp1L);
            lp2L += g * (lp1L - lp2L);
            lp1R += g * (std::tanh(0.62 * sumR) - lp1R);
            lp2R += g * (lp1R - lp2R);
            out.left[i] = static_cast<float>(lp2L + 0.22 * std::tanh(0.45 * sumL) * u * u);
            out.right[i] = static_cast<float>(lp2R + 0.22 * std::tanh(0.45 * sumR) * u * u);
        }
    } else if (kind == SourceKind::pluckHarp) {
        // 8 cleanly separated monophonic acoustic harp / nylon / koto / celesta plucks (octave-pure C3/C4/C5)
        // with zero overlapping tails so Prism attacks punch cleanly and Silk freezes into singing resonance!
        constexpr double kNotes[8] = {130.813, 261.626, 261.626, 261.626, 523.251, 261.626, 523.251, 261.626};
        constexpr int kCount = 8;
        const std::size_t segLen = frames / kCount;
        for (int k = 0; k < kCount; ++k) {
            const std::size_t start = static_cast<std::size_t>(k) * segLen;
            const std::size_t end = (k + 1 == kCount) ? frames : (start + segLen);
            const double f0 = kNotes[k];
            const double bright = static_cast<double>(k) / static_cast<double>(kCount - 1);
            const auto weights = harmonicWeights<14>(1.0, 1.10 - 0.35 * bright);
            for (std::size_t i = start; i < end; ++i) {
                const double dt = static_cast<double>(i - start) / sr;
                const double segU = static_cast<double>(i - start) / static_cast<double>(end - start);
                const double tailGate =
                    (segU > 0.88) ? (0.5 * (1.0 + std::cos(hba::dsp::kPi * (segU - 0.88) / 0.12))) : 1.0;
                const double att = 1.0 - std::exp(-dt / 0.0014);
                double sL = 0.0, sR = 0.0;
                for (int h = 1; h <= 14; ++h) {
                    const double fh = f0 * static_cast<double>(h);
                    if (fh > 0.42 * sr)
                        break;
                    const double tau = (1.10 / (1.0 + (0.48 - 0.22 * bright) * static_cast<double>(h * h)));
                    const double amp = weights[static_cast<std::size_t>(h)] * std::exp(-dt / tau);
                    sL += amp * std::sin(hba::dsp::kTwoPi * fh * 0.9994 * dt + 0.10 * h);
                    sR += amp * std::sin(hba::dsp::kTwoPi * fh * 1.0006 * dt + 0.24 * h);
                }
                const double pluck = (0.14 + 0.14 * bright) * std::exp(-dt / 0.0022) * rng.nextBipolar();
                out.left[i] = static_cast<float>((att * sL + pluck) * tailGate);
                out.right[i] = static_cast<float>((att * sR - 0.7 * pluck) * tailGate);
            }
        }
    } else {
        // Rain & Foley: organic stereo misty rain bed + cleanly separated woody kalimba, droplets & pure chimes.
        double airL = 0.0, airR = 0.0;
        for (std::size_t i = 0u; i < frames; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(frames);
            const double nL = rng.nextBipolar();
            const double nR = rng.nextBipolar();
            airL = 0.78 * airL + 0.22 * nL;
            airR = 0.78 * airR + 0.22 * nR;
            const double bedAmt = 0.045 + 0.065 * (1.0 - u);
            out.left[i] = static_cast<float>(bedAmt * (nL - airL));
            out.right[i] = static_cast<float>(bedAmt * (nR - airR));
        }
        // 16 cleanly separated organic gestures (pure octave pitches 220/440 Hz -> harmonious over any chord!).
        constexpr int kEvents = 16;
        const std::size_t segLen = frames / kEvents;
        for (int e = 0; e < kEvents; ++e) {
            const std::size_t start = static_cast<std::size_t>(e) * segLen;
            const std::size_t end = (e + 1 == kEvents) ? frames : (start + segLen);
            const double baseF = (e >= 8) ? 440.0 : 220.0;
            const double pan = (e % 2 == 0 ? -0.45 : 0.45) * (0.45 + 0.55 * rng.nextUnit());
            const double gL = std::cos(0.25 * hba::dsp::kPi * (pan + 1.0));
            const double gR = std::sin(0.25 * hba::dsp::kPi * (pan + 1.0));
            const bool isDrop = (e % 3 == 0);
            const bool isChime = (e >= 10);
            double ph = 0.0;
            for (std::size_t i = start; i < end; ++i) {
                const double dt = static_cast<double>(i - start) / sr;
                const double segU = static_cast<double>(i - start) / static_cast<double>(end - start);
                const double tailGate =
                    (segU > 0.85) ? (0.5 * (1.0 + std::cos(hba::dsp::kPi * (segU - 0.85) / 0.15))) : 1.0;
                double val = 0.0;
                if (isDrop) {
                    const double f = baseF * (1.0 + 0.50 * (1.0 - std::exp(-dt / 0.016)));
                    ph += hba::dsp::kTwoPi * f / sr;
                    val = 0.65 * (1.0 - std::exp(-dt / 0.0012)) * std::exp(-dt / 0.065) * std::sin(ph);
                } else if (isChime) {
                    const double att = 1.0 - std::exp(-dt / 0.002);
                    val = 0.58 * att *
                          (std::exp(-dt / 0.30) * std::sin(hba::dsp::kTwoPi * baseF * dt) +
                           0.38 * std::exp(-dt / 0.20) * std::sin(hba::dsp::kTwoPi * baseF * 2.0 * dt) +
                           0.16 * std::exp(-dt / 0.12) * std::sin(hba::dsp::kTwoPi * baseF * 3.0 * dt));
                } else {
                    const double att = 1.0 - std::exp(-dt / 0.0012);
                    val = 0.72 * att *
                          (std::exp(-dt / 0.13) * std::sin(hba::dsp::kTwoPi * baseF * dt) +
                           0.28 * std::exp(-dt / 0.045) * std::sin(hba::dsp::kTwoPi * baseF * 2.0 * dt));
                }
                out.left[i] += static_cast<float>(val * gL * tailGate);
                out.right[i] += static_cast<float>(val * gR * tailGate);
            }
        }
    }

    normalizeAndDcBlock(out.left, out.right, 0.20);
    analyzeTerrain(out, generation);
}

} // namespace ts
