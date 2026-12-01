// SPDX-License-Identifier: AGPL-3.0-or-later
// Enhanced GPU visuals for Lineage 2.0's five XY performance worlds:
//   0. SCULPT   — 3D perspective topographic frequency terrain driven by REAL Filter 1 & Filter 2 laws
//   1. REESE    — 7-voice bioluminescent plasma ribbons driven by REAL voicePhases + locked emerald sub spine
//   2. STRATA   — 3-layer geological resampling canyon: printed Gen 2..N waveform, live Gen 1 scope, sub floor
//   3. DISPERSE — Chromatic 6-stage allpass phase caustics refracting sea-emerald -> cyan -> amber
//   4. ABYSS    — Sub-harmonic gravity rings, 360° phase-rotator compass arc, 2nd/3rd warmth orbitals
#include "strata_art.h"

#include "ln/dsp_law.h"
#include "theme.h"

#include <hba/ui/controls.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ln::ui {

namespace {
using hba::ui::kUiPi;
constexpr float kTwoPi = 2.0f * kUiPi;

inline unsigned tintWhite(unsigned base, float mixW, float alpha) {
    return hba::ui::colour::withAlpha(hba::ui::colour::lerpArgb(base, 0xffffffffu, std::clamp(mixW, 0.0f, 1.0f)),
                                      std::clamp(alpha, 0.0f, 1.0f));
}

inline float logFreqNorm(float hz) {
    return std::clamp(std::log(std::max(hz, 20.0f) / 20.0f) / std::log(1000.0f), 0.0f, 1.0f);
}

// Refined obsidian chamber illuminated by a soft GPU radial gradient tracking the XY puck + live spectrum haze.
void drawAtmosphere(visage::Canvas& canvas, float x, float y, float w, float h, unsigned accent, float px, float py,
                    float energy, const StrataMotion& m, float scale, float alpha) {
    const unsigned bg = hba::ui::colour::withAlpha(
        hba::ui::colour::lerpArgb(0xff09090bu, hba::ui::colour::scaleRgb(accent, 0.14f), 0.55f), alpha);
    canvas.setColor(bg);
    canvas.rectangle(x, y, w, h);

    const float gx = x + px * w;
    const float gy = y + (1.0f - py) * h;
    const float rx = w * (0.44f + 0.12f * energy);
    const float ry = h * (0.68f + 0.18f * energy);
    canvas.setColor(
        visage::Brush::radial(visage::Gradient(hba::ui::colour::withAlpha(accent, (0.14f + 0.10f * energy) * alpha),
                                               hba::ui::colour::withAlpha(accent, 0.0f)),
                              {gx, gy}, rx, ry));
    canvas.rectangle(x, y, w, h);

    // Subtle geological coordinate hairlines
    constexpr int kCols = 10;
    constexpr int kRows = 5;
    canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, 0.032f * alpha));
    for (int c = 1; c < kCols; ++c) {
        const float lx = x + (static_cast<float>(c) / static_cast<float>(kCols)) * w;
        canvas.rectangle(lx, y, 1.0f, h);
    }
    for (int r = 1; r < kRows; ++r) {
        const float ly = y + (static_cast<float>(r) / static_cast<float>(kRows)) * h;
        canvas.rectangle(x, ly, w, 1.0f);
    }

    // Subtle real-time FFT spectrum veil along the floor when sounding
    if (m.sounding) {
        const auto n = m.spectrumDb.size();
        const float bw = w / static_cast<float>(n);
        for (std::size_t i = 0; i < n; i += 2) {
            const float lvl = std::clamp((m.spectrumDb[i] + 72.0f) / 68.0f, 0.0f, 1.0f);
            if (lvl <= 0.03f)
                continue;
            const float bh = h * 0.24f * lvl * lvl;
            canvas.setColor(hba::ui::colour::withAlpha(accent, 0.065f * lvl * alpha));
            canvas.rectangle(x + static_cast<float>(i) * bw, y + h - bh, std::max(1.5f * scale, bw * 1.8f), bh);
        }
    }
}

// 0. SCULPT — 3D Perspective Topographic Frequency Terrain driven by REAL Filter 1 + Filter 2 response laws
void drawSculptWorld(visage::Canvas& canvas, float x, float y, float w, float h, const StrataMotion& m, float scale,
                     float alpha) {
    const unsigned col = worldColour::sculpt;
    const float energy = std::clamp(m.rms * 1.45f + m.drive * 0.35f, 0.0f, 1.0f);
    drawAtmosphere(canvas, x, y, w, h, col, m.x, m.y, energy, m, scale, alpha);

    // Emerald Sub-Split protection zone on the left
    const float subX = x + logFreqNorm(m.subSplit) * w;
    canvas.setColor(hba::ui::colour::withAlpha(worldColour::sub, (0.045f + 0.045f * m.subPeak) * alpha));
    canvas.rectangle(x, y, std::max(4.0f * scale, subX - x), h);
    canvas.setColor(hba::ui::colour::withAlpha(worldColour::sub, (0.32f + 0.25f * m.subPeak) * alpha));
    canvas.rectangle(subX, y, 1.2f * scale, h);

    // Cached real combined Filter 1 + Filter 2 dB response across 84 log-spaced points
    constexpr int kPts = 84;
    static const auto kHzGrid = [] {
        std::array<double, kPts + 1> grid{};
        for (int i = 0; i <= kPts; ++i)
            grid[static_cast<std::size_t>(i)] =
                20.0 * std::pow(1000.0, static_cast<double>(i) / static_cast<double>(kPts));
        return grid;
    }();
    struct SculptCache {
        bool valid = false;
        Filt1Mode f1Mode = Filt1Mode::lp24;
        Filt2Mode f2Mode = Filt2Mode::dualNotch;
        float f1Hz = 0.0f, f1Res = 0.0f, tone = 0.0f;
        float f2Hz = 0.0f, f2Res = 0.0f, width = 0.0f;
        double osRate = 0.0;
        std::array<float, kPts + 1> resp{};
    };
    thread_local SculptCache cache{};
    if (!cache.valid || cache.f1Mode != m.filt1Mode || cache.f2Mode != m.filt2Mode || cache.f1Hz != m.filt1Hz ||
        cache.f1Res != m.filt1Res || cache.tone != m.tone || cache.f2Hz != m.filt2Hz || cache.f2Res != m.filt2Res ||
        cache.width != m.width || cache.osRate != m.osRate) {
        cache.valid = true;
        cache.f1Mode = m.filt1Mode;
        cache.f2Mode = m.filt2Mode;
        cache.f1Hz = m.filt1Hz;
        cache.f1Res = m.filt1Res;
        cache.tone = m.tone;
        cache.f2Hz = m.filt2Hz;
        cache.f2Res = m.filt2Res;
        cache.width = m.width;
        cache.osRate = m.osRate;
        for (int i = 0; i <= kPts; ++i) {
            const double hz = kHzGrid[static_cast<std::size_t>(i)];
            const double f1Db = (m.filt1Mode == Filt1Mode::freqShift)
                                    ? 0.0
                                    : std::clamp(law::toDb(std::abs(law::filt1Response(m.filt1Mode, hz, m.filt1Hz,
                                                                                       m.filt1Res, m.tone, m.osRate))),
                                                 -26.0, 18.0);
            const double f2Db = std::clamp(law::toDb(std::abs(law::filt2Response(m.filt2Mode, hz, m.filt2Hz, m.filt2Res,
                                                                                 m.width, false, m.osRate))),
                                           -26.0, 18.0);
            cache.resp[static_cast<std::size_t>(i)] =
                static_cast<float>(std::clamp((f1Db + f2Db * 0.85) / 28.0, -0.85, 1.15));
        }
    }
    const auto& resp = cache.resp;

    constexpr int kRidges = 16;
    for (int r = 0; r < kRidges; ++r) {
        const float depth = static_cast<float>(r) / static_cast<float>(kRidges - 1);
        const float persp = 0.64f + 0.36f * depth;
        const float baseY = h * (0.28f + 0.62f * std::pow(depth, 1.16f));
        const float amp = h * (0.17f + 0.14f * m.drive + 0.08f * energy) * persp;
        const float xSpan = w * (0.80f + 0.20f * depth);
        const float xOff = (w - xSpan) * 0.5f;

        visage::Path ridge;
        for (int i = 0; i <= kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts);
            const float shape = resp[static_cast<std::size_t>(i)];
            const float wave = 0.09f * std::sin(u * kTwoPi * 3.5f - m.phase * 1.3f + depth * 4.4f);
            const int scIdx = std::clamp(static_cast<int>(u * static_cast<float>(Visuals::kScopePoints - 1)), 0,
                                         Visuals::kScopePoints - 1);
            const float sc = m.scope[static_cast<std::size_t>(scIdx)];
            const float elev = (shape + wave + 0.18f * sc * depth) * (0.25f + 0.75f * std::sin(kUiPi * u));
            const float sx = xOff + u * xSpan;
            const float sy = std::clamp(baseY - elev * amp, 10.0f * scale, h - 8.0f * scale);
            if (i == 0)
                ridge.moveTo(sx, sy);
            else
                ridge.lineTo(sx, sy);
        }

        const unsigned rCol = depth < 0.45f ? hba::ui::colour::lerpArgb(worldColour::strata, col, depth / 0.45f)
                                            : hba::ui::colour::lerpArgb(col, 0xffffebbau, (depth - 0.45f) * 0.48f);
        const float a = (0.12f + 0.76f * depth * depth) * alpha;
        if (r >= kRidges - 3) {
            canvas.setColor(hba::ui::colour::withAlpha(col, 0.18f * depth * alpha));
            canvas.stroke(ridge, x, y, w, h, 4.8f * scale);
        }
        canvas.setColor(hba::ui::colour::withAlpha(rCol, a));
        canvas.stroke(ridge, x, y, w, h, (0.9f + 1.45f * depth) * scale);
    }

    // Two luminous beacons pinned at the true log-frequency positions of Filter 1 & Filter 2
    const float b1x = x + logFreqNorm(m.filt1Hz) * w;
    const float b1y = y + h * (0.48f - 0.24f * m.filt1Res);
    const float b2x = x + logFreqNorm(m.filt2Hz) * w;
    const float b2y = y + h * (0.56f - 0.20f * m.filt2Res);
    const float r1 = (6.5f + 4.5f * energy) * scale;
    const float r2 = (5.5f + 3.5f * energy) * scale;

    canvas.setColor(hba::ui::colour::withAlpha(col, 0.26f * alpha));
    canvas.circle(b1x - r1 * 2.2f, b1y - r1 * 2.2f, r1 * 4.4f);
    canvas.setColor(tintWhite(col, 0.45f, 0.94f * alpha));
    canvas.circle(b1x - r1, b1y - r1, 2.0f * r1);

    canvas.setColor(hba::ui::colour::withAlpha(worldColour::reese, 0.26f * alpha));
    canvas.circle(b2x - r2 * 2.2f, b2y - r2 * 2.2f, r2 * 4.4f);
    canvas.setColor(tintWhite(worldColour::reese, 0.35f, 0.88f * alpha));
    canvas.circle(b2x - r2, b2y - r2, 2.0f * r2);
}

// 1. REESE — 7 Braided Bioluminescent Plasma Unison Ribbons + Locked Emerald Sub Spine
void drawReeseWorld(visage::Canvas& canvas, float x, float y, float w, float h, const StrataMotion& m, float scale,
                    float alpha) {
    const unsigned col = worldColour::reese;
    const float energy = std::clamp(m.rms * 1.45f + m.width * 0.30f, 0.0f, 1.0f);
    drawAtmosphere(canvas, x, y, w, h, col, m.x, m.y, energy, m, scale, alpha);

    const float cy = h * 0.50f;
    const float spreadH = h * (0.14f + 0.27f * m.width);

    // Locked emerald sub-anchor sine spine running dead-center
    {
        visage::Path sub;
        constexpr int kSubPts = 96;
        for (int i = 0; i <= kSubPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kSubPts);
            const float sy = cy + std::sin(u * kTwoPi * 2.0f + m.subPhase * kTwoPi / 360.0f - m.phase * 1.6f) *
                                      (6.0f + 16.0f * m.subPeak) * scale;
            if (i == 0)
                sub.moveTo(u * w, sy);
            else
                sub.lineTo(u * w, sy);
        }
        canvas.setColor(hba::ui::colour::withAlpha(worldColour::sub, (0.20f + 0.16f * m.subPeak) * alpha));
        canvas.stroke(sub, x, y, w, h, 5.5f * scale);
        canvas.setColor(tintWhite(worldColour::sub, 0.35f, (0.62f + 0.32f * m.subPeak) * alpha));
        canvas.stroke(sub, x, y, w, h, 1.8f * scale);
    }

    // 7 unison plasma ribbons driven by real live voicePhases[0..6]
    constexpr int kSteps = 108;
    constexpr std::array<unsigned, 7> kStrandCols{worldColour::abyss, worldColour::disperse, worldColour::reese,
                                                  0xffffffffu,        worldColour::reese,    worldColour::disperse,
                                                  worldColour::strata};

    for (int v = 0; v < 7; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const float normV = (static_cast<float>(v) - 3.0f) / 3.0f;
        const float freqMult = 1.6f + 0.42f * static_cast<float>(std::abs(v - 3)) + 1.8f * m.tone;
        const float vPhase = m.voicePhases[vi] * kTwoPi + m.phase * (1.2f + 0.35f * normV);
        const unsigned sCol = kStrandCols[vi];

        visage::Path strand;
        for (int i = 0; i <= kSteps; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kSteps);
            const float env = std::sin(kUiPi * u);
            const float pull = std::exp(-0.5f * std::pow((u - m.x) / 0.22f, 2.0f));
            const float beat = std::sin(u * kTwoPi * freqMult + vPhase);
            const float syncHarm = 0.28f * m.tone * std::sin(u * kTwoPi * (freqMult * 2.5f) - vPhase * 1.3f);
            const float sy = cy + normV * spreadH * (0.45f + 0.55f * env) +
                             (beat + syncHarm) * (20.0f + 32.0f * energy + 24.0f * pull) * scale * env;
            const float sx = u * w;
            if (i == 0)
                strand.moveTo(sx, sy);
            else
                strand.lineTo(sx, sy);
        }

        canvas.setColor(hba::ui::colour::withAlpha(sCol, (0.14f + 0.12f * energy) * alpha));
        canvas.stroke(strand, x, y, w, h, (v == 3 ? 5.6f : 3.8f) * scale);
        canvas.setColor(tintWhite(sCol, v == 3 ? 0.55f : 0.25f, (v == 3 ? 0.94f : 0.68f) * alpha));
        canvas.stroke(strand, x, y, w, h, (v == 3 ? 2.2f : 1.45f) * scale);
    }

    // Interference resonance nodes along the focal plane
    constexpr int kNodes = 5;
    for (int k = 0; k < kNodes; ++k) {
        const float u = 0.16f + 0.68f * (static_cast<float>(k) / static_cast<float>(kNodes - 1));
        const float nx = x + u * w;
        const float beat = 0.5f + 0.5f * std::sin(m.phase * 2.4f + static_cast<float>(k) * 1.4f);
        const float ny = y + cy + std::sin(u * kTwoPi * 2.0f + m.phase) * spreadH * 0.58f * (m.y - 0.5f) * 2.0f;
        const float r = (4.0f + 5.0f * beat * (0.4f + 0.6f * energy)) * scale;
        canvas.setColor(hba::ui::colour::withAlpha(col, 0.24f * beat * alpha));
        canvas.circle(nx - r * 2.2f, ny - r * 2.2f, r * 4.4f);
        canvas.setColor(tintWhite(col, 0.5f, (0.45f + 0.50f * beat) * alpha));
        canvas.circle(nx - r, ny - r, 2.0f * r);
    }
}

// 2. STRATA — 3-Layer Geological Resampling Canyon (Gen 2..N printed strata, Gen 1 live scope, Sub floor)
void drawStrataWorld(visage::Canvas& canvas, float x, float y, float w, float h, const StrataMotion& m, float scale,
                     float alpha) {
    const unsigned col = worldColour::strata;
    const float energy = std::clamp(m.rms * 1.4f + m.genMix * 0.4f, 0.0f, 1.0f);
    drawAtmosphere(canvas, x, y, w, h, col, m.x, m.y, energy, m, scale, alpha);

    const float padX = 22.0f * scale;
    const float waveW = std::max(20.0f, w - 2.0f * padX);
    const float loopX0 = x + padX + m.loopStart * waveW;
    const float loopX1 = x + padX + m.loopEnd * waveW;

    // Active Gen-2..N loop aperture window
    if (m.hasPrint) {
        canvas.setColor(hba::ui::colour::withAlpha(col, (0.075f + 0.085f * m.genMix) * alpha));
        canvas.rectangle(loopX0, y + 14.0f * scale, std::max(2.0f * scale, loopX1 - loopX0), h - 28.0f * scale);
        canvas.setColor(hba::ui::colour::withAlpha(col, 0.48f * alpha));
        canvas.rectangle(loopX0, y + 14.0f * scale, 1.5f * scale, h - 28.0f * scale);
        canvas.rectangle(loopX1 - 1.5f * scale, y + 14.0f * scale, 1.5f * scale, h - 28.0f * scale);
    }

    // Layer A (Bottom): Emerald Sub-Floor sedimentary sine strata
    {
        const float subY = h * 0.82f;
        visage::Path p;
        constexpr int kPts = 84;
        for (int i = 0; i <= kPts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kPts);
            const float sy = subY + std::sin(u * kTwoPi * 3.0f - m.phase * 1.8f) * (8.0f + 14.0f * m.subPeak) * scale;
            if (i == 0)
                p.moveTo(padX + u * waveW, sy);
            else
                p.lineTo(padX + u * waveW, sy);
        }
        canvas.setColor(hba::ui::colour::withAlpha(worldColour::sub, 0.22f * alpha));
        canvas.stroke(p, x, y, w, h, 4.2f * scale);
        canvas.setColor(tintWhite(worldColour::sub, 0.25f, 0.82f * alpha));
        canvas.stroke(p, x, y, w, h, 1.7f * scale);
    }

    // Layer B (Middle): Sea-Emerald Gen-1 Live Oscilloscope Stratum
    {
        const float midY = h * 0.59f;
        visage::Path p;
        for (std::size_t i = 0; i < Visuals::kScopePoints; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(Visuals::kScopePoints - 1);
            const float sy = midY - m.scope[i] * h * 0.14f;
            if (i == 0)
                p.moveTo(padX + u * waveW, sy);
            else
                p.lineTo(padX + u * waveW, sy);
        }
        canvas.setColor(hba::ui::colour::withAlpha(worldColour::reese, 0.22f * alpha));
        canvas.stroke(p, x, y, w, h, 4.2f * scale);
        canvas.setColor(tintWhite(worldColour::reese, 0.22f, (0.48f + 0.44f * (1.0f - m.genMix * 0.5f)) * alpha));
        canvas.stroke(p, x, y, w, h, 1.7f * scale);
    }

    // Layer C (Foreground Hero): Sculptural Printed Gen-2..N Strata Waveform Canyon
    {
        const float topY = h * 0.31f;
        const float maxAmp = h * 0.21f;
        constexpr int kN = PrintBuffer::kWaveformPoints;
        // Stack echo halos behind the foreground canyon when Gen >= 3!
        const int echoes = std::clamp(m.generation - 2, 0, 2);
        for (int e = echoes; e >= 1; --e) {
            const float shiftY = static_cast<float>(e) * 5.0f * scale;
            visage::Path ghost;
            for (int i = 0; i < kN; i += 2) {
                const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
                const float pk = m.printPeaks[static_cast<std::size_t>(i)];
                const float sx = padX + u * waveW;
                const float sy = topY - pk * maxAmp * 0.85f - shiftY;
                if (i == 0)
                    ghost.moveTo(sx, sy);
                else
                    ghost.lineTo(sx, sy);
            }
            canvas.setColor(hba::ui::colour::withAlpha(worldColour::sculpt, (0.34f / static_cast<float>(e)) * alpha));
            canvas.stroke(ghost, x, y, w, h, 1.4f * scale);
        }

        visage::Path upper, lower;
        for (int i = 0; i < kN; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(kN - 1);
            const float pk = m.hasPrint ? m.printPeaks[static_cast<std::size_t>(i)]
                                        : (0.14f + 0.12f * std::abs(std::sin(u * 15.0f + m.phase * 0.5f)));
            const bool inside = !m.hasPrint || (u >= m.loopStart && u <= m.loopEnd);
            const float amp = pk * maxAmp * (inside ? 1.0f : 0.40f);
            const float sx = padX + u * waveW;
            if (i == 0) {
                upper.moveTo(sx, topY - amp);
                lower.moveTo(sx, topY + amp);
            } else {
                upper.lineTo(sx, topY - amp);
                lower.lineTo(sx, topY + amp);
            }
            if ((i & 1) == 0) {
                const unsigned barCol = inside ? hba::ui::colour::lerpArgb(col, worldColour::sculpt, pk * 0.45f)
                                               : hba::ui::colour::withAlpha(col, 0.25f);
                canvas.setColor(hba::ui::colour::withAlpha(barCol, (inside ? (0.30f + 0.42f * pk) : 0.14f) * alpha));
                canvas.rectangle(x + sx, y + topY - amp, std::max(1.2f * scale, waveW / static_cast<float>(kN) * 1.2f),
                                 std::max(1.5f * scale, 2.0f * amp));
            }
        }
        canvas.setColor(hba::ui::colour::withAlpha(col, 0.26f * alpha));
        canvas.stroke(upper, x, y, w, h, 4.2f * scale);
        canvas.stroke(lower, x, y, w, h, 4.2f * scale);
        canvas.setColor(tintWhite(col, 0.42f, 0.94f * alpha));
        canvas.stroke(upper, x, y, w, h, 1.8f * scale);
        canvas.stroke(lower, x, y, w, h, 1.5f * scale);
    }

    // Playhead laser cutting across all three strata layers (+ shimmering live grain swarm in Freeze mode!)
    if (m.hasPrint) {
        if (m.isFreeze && m.activeGrainCount > 0) {
            const float topY = y + h * 0.31f;
            const int cnt = std::clamp(m.activeGrainCount, 0, TelemetrySnapshot::kMaxVisualGrains);
            for (int gi = 0; gi < cnt; ++gi) {
                const auto& gv = m.grains[static_cast<std::size_t>(gi)];
                if (gv.env <= 0.01f)
                    continue;
                const float gx = x + padX + std::clamp(gv.posNorm, 0.0f, 1.0f) * waveW;
                const float gy = topY - gv.pan * h * 0.14f;
                const float r = (3.5f + 5.5f * gv.env) * scale;
                const unsigned gCol = gv.dir < 0.0f ? worldColour::abyss : worldColour::reese;
                canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.24f * gv.env * alpha));
                canvas.circle(gx - r * 2.2f, gy - r * 2.2f, r * 4.4f);
                canvas.setColor(hba::ui::colour::withAlpha(gCol, 0.42f * gv.env * alpha));
                canvas.rectangle(gx - 1.2f * scale, gy - h * 0.14f * gv.env, 2.4f * scale, h * 0.28f * gv.env);
                canvas.setColor(tintWhite(gCol, 0.55f, (0.55f + 0.40f * gv.env) * alpha));
                canvas.circle(gx - r * 0.65f, gy - r * 0.65f, r * 1.3f);
            }
        }
        const float phX = x + padX + m.playheadNorm * waveW;
        canvas.setColor(hba::ui::colour::withAlpha(col, 0.28f * alpha));
        canvas.rectangle(phX - 3.5f * scale, y + 12.0f * scale, 7.0f * scale, h - 24.0f * scale);
        canvas.setColor(hba::ui::colour::withAlpha(0xffffffffu, 0.92f * alpha));
        canvas.rectangle(phX - 0.9f * scale, y + 12.0f * scale, 1.8f * scale, h - 24.0f * scale);
    }
}

// 3. DISPERSE — Fluid Elastic Phase Caustics & Chromatic Allpass Refraction
void drawDisperseWorld(visage::Canvas& canvas, float x, float y, float w, float h, const StrataMotion& m, float scale,
                       float alpha) {
    const unsigned col = worldColour::disperse;
    const float energy = std::clamp(m.rms * 1.4f + m.disperse * 0.45f, 0.0f, 1.0f);
    drawAtmosphere(canvas, x, y, w, h, col, m.x, m.y, energy, m, scale, alpha);

    const float cx = w * (0.25f + 0.50f * m.x);
    const float cy = h * (0.65f - 0.30f * m.y);
    const float maxR = std::hypot(w, h) * 0.54f;

    constexpr int kRings = 14;
    constexpr int kSegs = 80;
    const float flow = std::fmod(std::fmod(m.phase * 0.42f, 1.0f) + 1.0f, 1.0f);

    for (int r = 0; r < kRings; ++r) {
        const float u = std::fmod(static_cast<float>(r) / static_cast<float>(kRings) + flow, 1.0f);
        const float rad = (18.0f * scale + u * maxR);
        const float fade = std::sin(kUiPi * u);
        const unsigned rCol = u < 0.5f ? hba::ui::colour::lerpArgb(worldColour::reese, col, u * 2.0f)
                                       : hba::ui::colour::lerpArgb(col, worldColour::sculpt, (u - 0.5f) * 2.0f);

        visage::Path caustic;
        for (int s = 0; s <= kSegs; ++s) {
            const float ang = (static_cast<float>(s) / static_cast<float>(kSegs)) * kTwoPi;
            const float smear =
                (0.04f + 0.22f * m.disperse) * std::sin(4.0f * ang - m.phase * 2.0f + u * 8.0f * (0.5f + m.density));
            const float warp2 = 0.06f * m.density * std::cos(7.0f * ang + m.phase * 1.5f);
            const float rr = rad * (1.0f + smear + warp2);
            const float sx = cx + std::cos(ang) * rr * 1.28f;
            const float sy = cy + std::sin(ang) * rr * 0.72f;
            if (s == 0)
                caustic.moveTo(sx, sy);
            else
                caustic.lineTo(sx, sy);
        }
        canvas.setColor(hba::ui::colour::withAlpha(rCol, (0.14f + 0.54f * fade) * alpha));
        canvas.stroke(caustic, x, y, w, h, (1.0f + 1.55f * fade) * scale);
    }

    const float coreR = (16.0f + 12.0f * energy) * scale;
    canvas.setColor(hba::ui::colour::withAlpha(col, 0.26f * alpha));
    canvas.circle(x + cx - coreR * 2.0f, y + cy - coreR * 2.0f, coreR * 4.0f);
    canvas.setColor(tintWhite(col, 0.45f, 0.90f * alpha));
    canvas.ring(x + cx - coreR, y + cy - coreR, 2.0f * coreR, 2.0f * scale);
}

// 4. ABYSS — Sub-Harmonic Gravitational Core, Phase Compass & Harmonic Warmth Orbitals
void drawAbyssWorld(visage::Canvas& canvas, float x, float y, float w, float h, const StrataMotion& m, float scale,
                    float alpha) {
    const unsigned col = worldColour::abyss;
    const float energy = std::clamp(m.rms * 1.25f + m.subPeak * 0.65f, 0.0f, 1.0f);
    drawAtmosphere(canvas, x, y, w, h, col, m.x, m.y, energy, m, scale, alpha);

    const float cx = x + w * (0.35f + 0.30f * m.x);
    const float cy = y + h * (0.56f - 0.14f * m.y);
    const float minDim = std::min(w, h);

    constexpr int kRings = 10;
    for (int i = 0; i < kRings; ++i) {
        const float u = static_cast<float>(i + 1) / static_cast<float>(kRings);
        const float pulse = 1.0f + 0.08f * m.subPeak * std::sin(m.phase * 2.6f - u * 5.0f);
        const float rx = minDim * (0.10f + 0.48f * u) * pulse * 1.38f;
        const float ry = minDim * (0.10f + 0.48f * u) * pulse * 0.78f;
        const unsigned rCol = u < 0.42f ? hba::ui::colour::lerpArgb(worldColour::sub, col, u / 0.42f) : col;
        visage::Path ell;
        constexpr int kSegs = 64;
        for (int s = 0; s <= kSegs; ++s) {
            const float a = (static_cast<float>(s) / static_cast<float>(kSegs)) * kTwoPi;
            const float px = (cx - x) + std::cos(a) * rx;
            const float py = (cy - y) + std::sin(a) * ry;
            if (s == 0)
                ell.moveTo(px, py);
            else
                ell.lineTo(px, py);
        }
        canvas.setColor(hba::ui::colour::withAlpha(rCol, (0.10f + 0.46f * (1.0f - u * 0.65f)) * alpha));
        canvas.stroke(ell, x, y, w, h, (1.0f + 1.7f * (1.0f - u)) * scale);
    }

    // Sub-Phase 360° vector needle rotating with real subPhase
    const float phaseAng = m.subPhase * kTwoPi / 360.0f - kUiPi * 0.5f;
    const float needleR = minDim * 0.34f;
    canvas.setColor(tintWhite(worldColour::sub, 0.35f, 0.78f * alpha));
    canvas.segment(cx, cy, cx + std::cos(phaseAng) * needleR * 1.35f, cy + std::sin(phaseAng) * needleR * 0.76f,
                   1.8f * scale, true);

    // 2nd & 3rd Harmonic Speaker-Warmth Orbitals
    for (int hOrd = 2; hOrd <= 3; ++hOrd) {
        const float ang = m.phase * static_cast<float>(hOrd) * 0.9f;
        const float rad = minDim * (hOrd == 2 ? 0.24f : 0.36f);
        const float ox = cx + std::cos(ang) * rad * 1.3f;
        const float oy = cy + std::sin(ang) * rad * 0.75f;
        const float orR = (4.5f + 7.0f * m.subWarmth) * scale;
        canvas.setColor(hba::ui::colour::withAlpha(worldColour::sculpt, (0.18f + 0.36f * m.subWarmth) * alpha));
        canvas.circle(ox - orR * 2.2f, oy - orR * 2.2f, orR * 4.4f);
        canvas.setColor(tintWhite(worldColour::sculpt, 0.35f, (0.35f + 0.60f * m.subWarmth) * alpha));
        canvas.circle(ox - orR, oy - orR, 2.0f * orR);
    }

    // Emerald Sub-Anchor Singularity Center
    const float coreR = (20.0f + 15.0f * m.subPeak) * scale;
    canvas.setColor(hba::ui::colour::withAlpha(worldColour::sub, (0.24f + 0.26f * m.subPeak) * alpha));
    canvas.circle(cx - coreR * 1.7f, cy - coreR * 1.7f, coreR * 3.4f);
    canvas.setColor(hba::ui::colour::withAlpha(0xff06070au, 0.94f * alpha));
    canvas.circle(cx - coreR, cy - coreR, 2.0f * coreR);
    canvas.setColor(tintWhite(worldColour::sub, 0.35f, 0.94f * alpha));
    canvas.ring(cx - coreR, cy - coreR, 2.0f * coreR, 2.4f * scale);
}

} // namespace

void drawStrataArt(visage::Canvas& canvas, int program, float x, float y, float w, float h, const StrataMotion& m,
                   float scale, float alpha) {
    if (w <= 2.0f || h <= 2.0f || alpha <= 0.004f)
        return;
    canvas.saveState();
    canvas.trimClampBounds(x, y, w, h);
    switch (std::clamp(program, 0, kPadProgramCount - 1)) {
    case 0:
        drawSculptWorld(canvas, x, y, w, h, m, scale, alpha);
        break;
    case 1:
        drawReeseWorld(canvas, x, y, w, h, m, scale, alpha);
        break;
    case 2:
        drawStrataWorld(canvas, x, y, w, h, m, scale, alpha);
        break;
    case 3:
        drawDisperseWorld(canvas, x, y, w, h, m, scale, alpha);
        break;
    case 4:
        drawAbyssWorld(canvas, x, y, w, h, m, scale, alpha);
        break;
    }
    canvas.restoreState();
}

} // namespace ln::ui
