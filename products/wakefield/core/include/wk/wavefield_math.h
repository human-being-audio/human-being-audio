// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Shared 2D nonlinear wavefield PDE constants, CFL stability law, and exact CPU reference solver.
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace wk {

inline constexpr int kGpuBatchSize = 256;
inline constexpr int kWavefieldLatencySamples = 768;
inline constexpr int kVisGridSize = 48;
inline constexpr std::array<int, 5> kGridSizes{64, 96, 128, 192, 256};

enum class SurfaceMode : std::uint8_t { bronzePlate = 0, liquidMembrane = 1, parabolicChamber = 2, floquetVortex = 3 };
enum class ClampShape : std::uint8_t { open = 0, slidingVice = 1, irisRing = 2, parabolicMirror = 3, doubleSlit = 4 };
enum class OrbitMode : std::uint8_t { manual = 0, machOrbit = 1, figure8Whip = 2, pickupOrbit = 3 };
enum class ComputeBackend : std::uint8_t { cpu = 0, metal = 1, d3d11 = 2, vulkan = 3 };

// Binary-identical 128-byte POD uploaded to Metal, Direct3D 11, and Vulkan compute shaders.
struct alignas(16) StepParams {
    float lambda0Sq = 0.12f;
    float lambdaHeadroom = 0.20f;
    float muSq = 0.0f;
    float betaNonlinear = 0.0f;

    float buckleGain = 0.0f;
    float sigma0 = 0.00015f;
    float sigma1 = 0.00045f;
    float nlDamp = 0.008f;

    float excX = 46.0f;
    float excY = 58.0f;
    float excVx = 0.0f;
    float excVy = 0.0f;

    float audioIn = 0.0f;
    float audioInR = 0.0f;
    float bowGain = 0.0f;
    float wakeGain = 0.0f;

    float pickLX = 86.0f;
    float pickLY = 44.0f;
    float pickRX = 86.0f;
    float pickRY = 84.0f;

    float clampPos = 0.94f;
    float clampStiff = 0.0f;
    float clampDamp = 0.0f;
    float pickupVelBlend = 0.82f;

    float floquetDepth = 0.0f;
    float floquetPhase = 0.0f;
    float floquetOrder = 12.0f;
    float tensionWarp = 0.0f;

    std::uint32_t clampShape = 0u;
    std::uint32_t edgeAbsorb = 0u;
    float excRadiusSq = 0.24f;
    float grainScale = 0.45f;
};
static_assert(sizeof(StepParams) == 128, "StepParams must remain 128 bytes across host and GPU shaders");

struct alignas(16) DispatchConstants {
    std::uint32_t gridN = 128;
    std::uint32_t stepOffset = 0;
    std::uint32_t numSteps = 1;
    std::uint32_t bufPhase = 0;
};
static_assert(sizeof(DispatchConstants) == 16, "DispatchConstants must remain 16 bytes");

// Exact Jury linear + tangent-CFL stability bound:
// (16/3) * (1 + floquetDepth) * (lambda0^2 + 1.125 * lambdaHeadroom) + 64 * mu^2 + 32 * sigma1 <= 3.64
inline void enforceStability(StepParams& p) noexcept HBA_NONBLOCKING {
    p.sigma1 = std::clamp(p.sigma1, 0.0f, 0.06f);
    p.sigma0 = std::max(0.0f, p.sigma0);
    p.muSq = std::max(0.0f, p.muSq);
    p.lambda0Sq = std::max(0.0004f, p.lambda0Sq);
    p.lambdaHeadroom = std::max(0.0f, p.lambdaHeadroom);
    p.floquetDepth = std::clamp(p.floquetDepth, 0.0f, 0.35f);
    p.clampStiff = std::max(0.0f, p.clampStiff);
    p.clampDamp = std::max(0.0f, p.clampDamp);
    p.pickupVelBlend = std::clamp(p.pickupVelBlend, 0.0f, 1.0f);

    const float floquetMul = 1.0f + p.floquetDepth;
    const float maxTotalEigen = 3.64f - 32.0f * p.sigma1;
    const float maxMuSq = (maxTotalEigen * 0.45f) / 64.0f;
    if (p.muSq > maxMuSq)
        p.muSq = maxMuSq;

    const float remEigen = maxTotalEigen - 64.0f * p.muSq;
    const float maxTangentLamSq = (remEigen * (3.0f / 16.0f)) / floquetMul;
    if (p.lambda0Sq > maxTangentLamSq * 0.90f)
        p.lambda0Sq = maxTangentLamSq * 0.90f;

    const float availHeadroom = (maxTangentLamSq - p.lambda0Sq) / 1.125f;
    if (p.lambdaHeadroom > availHeadroom)
        p.lambdaHeadroom = std::max(0.0f, availHeadroom);
}

inline float smoothstep01(float edge0, float edge1, float x) noexcept HBA_NONBLOCKING {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float computeWallMask(float fx, float fy, float n, const StepParams& p) noexcept HBA_NONBLOCKING {
    if (p.clampShape == 0u || (p.clampStiff <= 1.0e-6f && p.clampDamp <= 1.0e-6f))
        return 0.0f;
    const float nx = fx / n;
    const float ny = fy / n;
    if (p.clampShape == 1u) {
        const float barX = std::clamp(p.clampPos, 0.14f, 0.96f) * n;
        return smoothstep01(barX - 1.5f, barX + 1.5f, fx);
    }
    if (p.clampShape == 2u) {
        const float dx = nx - 0.5f;
        const float dy = ny - 0.5f;
        const float r = std::sqrt(dx * dx + dy * dy);
        const float rInner = std::clamp(p.clampPos, 0.04f, 0.42f);
        const float innerMask = 1.0f - smoothstep01(rInner - 0.018f, rInner + 0.018f, r);
        const float outerMask = smoothstep01(0.455f, 0.485f, r);
        return std::max(innerMask, outerMask);
    }
    if (p.clampShape == 3u) {
        const float dy = ny - 0.5f;
        const float curve = 0.75f * dy * dy;
        const float leftMirrorX = (0.14f + 0.20f * std::clamp(p.clampPos, 0.0f, 1.0f)) + curve;
        const float rightMirrorX = (0.90f - 0.16f * std::clamp(p.clampPos, 0.0f, 1.0f)) - 0.55f * curve;
        const float mL = 1.0f - smoothstep01(leftMirrorX - 0.020f, leftMirrorX + 0.020f, nx);
        const float mR = smoothstep01(rightMirrorX - 0.020f, rightMirrorX + 0.020f, nx);
        return std::max(mL, mR);
    }
    if (p.clampShape == 4u) {
        const float wallX = std::clamp(p.clampPos, 0.20f, 0.80f) * n;
        const float xBand = 1.0f - smoothstep01(1.2f, 3.0f, std::fabs(fx - wallX));
        const float slit1 = 1.0f - smoothstep01(0.035f, 0.065f, std::fabs(ny - 0.34f));
        const float slit2 = 1.0f - smoothstep01(0.035f, 0.065f, std::fabs(ny - 0.66f));
        return xBand * (1.0f - std::max(slit1, slit2));
    }
    return 0.0f;
}

inline float surfaceGrain(float x, float y) noexcept HBA_NONBLOCKING {
    return 0.50f * std::sin(x * 1.73f + y * 0.91f) + 0.32f * std::cos(x * 2.89f - y * 2.41f) +
           0.18f * std::sin(x * 5.17f + y * 4.63f);
}

inline float catmullRom(float p0, float p1, float p2, float p3, float t) noexcept HBA_NONBLOCKING {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

// Nonlinear tension stiffening law shared by engine & Surface page display.
inline float effectiveWaveSpeedRatio(float strain, float beta, float lam0Sq, float headroom,
                                     float warp = 0.0f) noexcept HBA_NONBLOCKING {
    const float arg = std::max(0.0f, beta * strain * strain + warp);
    const float lamSq = lam0Sq + headroom * (arg / (1.0f + arg));
    return std::sqrt(lamSq / std::max(1.0e-5f, lam0Sq));
}

// Stribeck friction + Mach wake gain curve shared by engine & Kinetic page display.
inline float kineticForceCurve(float speed, float c0, float bowGain, float wakeGain) noexcept HBA_NONBLOCKING {
    if (speed <= 1.0e-5f)
        return 0.0f;
    const float bowAmp = bowGain * (speed / (speed + 0.035f)) * 0.35f;
    const float wakeAmp = wakeGain * std::min(speed * 4.2f, 2.2f) * 0.55f;
    const float mach = speed / std::max(0.04f, c0);
    const float machBoost = mach >= 1.0f ? (1.0f + 0.35f * std::min(mach - 1.0f, 2.0f)) : 1.0f;
    return (bowAmp + wakeAmp) * machBoost;
}

inline void downsampleFieldToVis(const float* field, int gridN,
                                 std::array<std::int8_t, kVisGridSize * kVisGridSize>& out) noexcept HBA_NONBLOCKING {
    if (field == nullptr || gridN <= 0) {
        for (auto& v : out)
            v = 0;
        return;
    }
    float peak = 0.06f;
    const int step = std::max(1, gridN / 16);
    for (int y = 0; y < gridN; y += step)
        for (int x = 0; x < gridN; x += step)
            peak = std::max(peak, std::fabs(field[y * gridN + x]));
    const float scale = 1.65f / peak;

    for (int vy = 0; vy < kVisGridSize; ++vy) {
        const int sy = (vy * gridN) / kVisGridSize;
        for (int vx = 0; vx < kVisGridSize; ++vx) {
            const int sx = (vx * gridN) / kVisGridSize;
            const float x = field[sy * gridN + sx] * scale;
            const float mapped = x / std::sqrt(1.0f + x * x);
            const int q = std::clamp(static_cast<int>(mapped * 127.0f), -127, 127);
            out[static_cast<std::size_t>(vy * kVisGridSize + vx)] = static_cast<std::int8_t>(q);
        }
    }
}

// Zero-allocation real-time-safe CPU reference solver (exact same discrete Hamiltonian PDE as GPU shaders).
class CpuWavefieldSolver {
  public:
    void prepare(int gridN) {
        gridN_ = std::clamp(gridN, 16, 256);
        const auto cells = static_cast<std::size_t>(gridN_ * gridN_);
        u0_.assign(cells, 0.0f);
        u1_.assign(cells, 0.0f);
        u2_.assign(cells, 0.0f);
        phase_ = 0;
    }

    void clear() noexcept HBA_NONBLOCKING {
        for (auto& v : u0_)
            v = 0.0f;
        for (auto& v : u1_)
            v = 0.0f;
        for (auto& v : u2_)
            v = 0.0f;
        phase_ = 0;
    }

    int gridN() const noexcept HBA_NONBLOCKING { return gridN_; }

    const float* currentField() const noexcept HBA_NONBLOCKING {
        const std::uint32_t ph = phase_ % 3u;
        return ph == 0u ? u1_.data() : (ph == 1u ? u2_.data() : u0_.data());
    }

    void processBatch(const StepParams* params, int count, float* outL, float* outR,
                      const std::atomic<bool>* cancel = nullptr) noexcept HBA_NONBLOCKING {
        const int n = gridN_;
        const float nf = static_cast<float>(n);
        const float halfN = 0.5f * nf;
        for (int s = 0; s < count; ++s) {
            if (cancel != nullptr && cancel->load(std::memory_order_relaxed))
                return;
            const StepParams& p = params[s];
            const std::uint32_t ph = phase_ % 3u;
            const float* uPrev = ph == 0u ? u0_.data() : (ph == 1u ? u1_.data() : u2_.data());
            const float* uCurr = ph == 0u ? u1_.data() : (ph == 1u ? u2_.data() : u0_.data());
            float* uNext = ph == 0u ? u2_.data() : (ph == 1u ? u0_.data() : u1_.data());

            const float pLc = sampleBicubic(uCurr, p.pickLX, p.pickLY);
            const float pLp = sampleBicubic(uPrev, p.pickLX, p.pickLY);
            const float pRc = sampleBicubic(uCurr, p.pickRX, p.pickRY);
            const float pRp = sampleBicubic(uPrev, p.pickRX, p.pickRY);
            const float velW = 2.8f * p.pickupVelBlend;
            const float posW = 0.45f * (1.0f - p.pickupVelBlend) + 0.12f * p.pickupVelBlend;
            outL[s] = velW * (pLc - pLp) + posW * pLc;
            outR[s] = velW * (pRc - pRp) + posW * pRc;

            const bool hasBiharm = p.muSq > 1.0e-9f;
            const bool hasFloquet = p.floquetDepth > 1.0e-6f;
            const bool hasNonlinear = p.betaNonlinear > 1.0e-7f;
            const bool hasBuckle = p.buckleGain > 1.0e-6f;
            const bool hasWall = p.clampStiff > 1.0e-7f || p.clampDamp > 1.0e-7f;
            const bool hasEdgeAbsorb = p.edgeAbsorb != 0u;
            const bool hasNlDamp = p.nlDamp > 1.0e-7f;
            const bool hasAudioR = std::fabs(p.audioInR) > 1.0e-7f;
            const float linearLsq = p.lambda0Sq + p.lambdaHeadroom * (p.tensionWarp / (1.0f + p.tensionWarp));
            const int margin = hasBiharm ? 2 : 1;
            const float speed = std::sqrt(p.excVx * p.excVx + p.excVy * p.excVy);
            const float grain = speed > 1.0e-5f ? surfaceGrain(p.excX, p.excY) : 0.0f;

            const int edgeCells = n * margin;
            for (int i = 0; i < edgeCells; ++i) {
                uNext[i] = 0.0f;
                uNext[n * n - edgeCells + i] = 0.0f;
            }

            for (int gy = margin; gy < n - margin; ++gy) {
                const int row = gy * n;
                for (int b = 0; b < margin; ++b) {
                    uNext[row + b] = 0.0f;
                    uNext[row + n - 1 - b] = 0.0f;
                }
                const float fy = static_cast<float>(gy);
                const float dyE = fy - p.excY;
                const float rdy = fy - (nf - 1.0f - p.excY);

                for (int gx = margin; gx < n - margin; ++gx) {
                    const int idx = row + gx;
                    const float fx = static_cast<float>(gx);
                    const float uC = uCurr[idx];
                    const float uP = uPrev[idx];
                    const float uL = uCurr[idx - 1];
                    const float uR = uCurr[idx + 1];
                    const float uD = uCurr[idx - n];
                    const float uU = uCurr[idx + n];
                    const float uDL = uCurr[idx - n - 1];
                    const float uDR = uCurr[idx - n + 1];
                    const float uUL = uCurr[idx + n - 1];
                    const float uUR = uCurr[idx + n + 1];

                    const float lap5 = (uL + uR + uD + uU) - 4.0f * uC;
                    float biharm = 0.0f;
                    if (hasBiharm) {
                        biharm = 20.0f * uC - 8.0f * (uL + uR + uD + uU) + 2.0f * (uDL + uDR + uUL + uUR) +
                                 (uCurr[idx - 2] + uCurr[idx + 2] + uCurr[idx - 2 * n] + uCurr[idx + 2 * n]);
                    }

                    float nlDivForce = 0.0f;
                    if (!hasNonlinear && !hasFloquet) {
                        const float lapDiag = (uDL + uDR + uUL + uUR) - 4.0f * uC;
                        nlDivForce = linearLsq * ((4.0f / 6.0f) * lap5 + (1.0f / 6.0f) * lapDiag);
                    } else {
                        const auto edgeFlux = [&](float du, float invLenSq, float mx,
                                                  float my) noexcept HBA_NONBLOCKING {
                            const float sv = du * du * invLenSq;
                            const float arg = p.betaNonlinear * sv + p.tensionWarp;
                            float lsq = p.lambda0Sq + p.lambdaHeadroom * (arg / (1.0f + arg));
                            if (hasFloquet) {
                                const float theta = std::atan2(my - halfN, mx - halfN);
                                lsq *= (1.0f + p.floquetDepth * std::cos(p.floquetOrder * theta - p.floquetPhase));
                            }
                            return lsq * du;
                        };

                        const float fluxCard =
                            edgeFlux(uL - uC, 1.0f, fx - 0.5f, fy) + edgeFlux(uR - uC, 1.0f, fx + 0.5f, fy) +
                            edgeFlux(uD - uC, 1.0f, fx, fy - 0.5f) + edgeFlux(uU - uC, 1.0f, fx, fy + 0.5f);
                        const float fluxDiag = edgeFlux(uDL - uC, 0.5f, fx - 0.5f, fy - 0.5f) +
                                               edgeFlux(uDR - uC, 0.5f, fx + 0.5f, fy - 0.5f) +
                                               edgeFlux(uUL - uC, 0.5f, fx - 0.5f, fy + 0.5f) +
                                               edgeFlux(uUR - uC, 0.5f, fx + 0.5f, fy + 0.5f);
                        nlDivForce = (4.0f / 6.0f) * fluxCard + (1.0f / 6.0f) * fluxDiag;
                    }

                    const float vC = uC - uP;
                    const float lap5Prev =
                        (uPrev[idx - 1] + uPrev[idx + 1] + uPrev[idx - n] + uPrev[idx + n]) - 4.0f * uP;
                    const float kvDamp = 2.0f * p.sigma1 * (lap5 - lap5Prev);

                    float buckle = 0.0f;
                    if (hasBuckle) {
                        const float u2 = 4.0f * uC * uC;
                        buckle = -p.buckleGain * (u2 / (1.0f + u2)) * uC;
                    }

                    const float wallM = hasWall ? computeWallMask(fx, fy, nf, p) : 0.0f;
                    const float kWall = p.clampStiff * wallM;
                    const float sWall = p.clampDamp * wallM;

                    float sEdge = 0.0f;
                    if (hasEdgeAbsorb) {
                        const float distEdge = std::min(std::min(fx, nf - 1.0f - fx), std::min(fy, nf - 1.0f - fy));
                        const float sponge = 1.0f - smoothstep01(1.0f, 6.0f, distEdge);
                        sEdge = 0.085f * sponge * sponge;
                    }

                    float sNl = 0.0f;
                    if (hasNlDamp) {
                        const float v2 = vC * vC;
                        sNl = p.nlDamp * (v2 / (0.04f + v2));
                    }
                    const float sTot = p.sigma0 + sWall + sEdge + sNl;

                    float fExt = 0.0f;
                    const float dxE = fx - p.excX;
                    const float d2 = dxE * dxE + dyE * dyE;
                    if (d2 < 36.0f) {
                        const float g = std::exp(-d2 * p.excRadiusSq);
                        float fKin = 0.0f;
                        if (speed > 1.0e-5f) {
                            if (p.bowGain > 1.0e-6f) {
                                const float bowAmp = p.bowGain * (speed / (speed + 0.035f));
                                const float vBow = std::clamp(speed * 1.8f, 0.0f, 0.65f);
                                const float vRel = vBow - vC;
                                constexpr float a = 24.0f;
                                const float stribeck = std::sqrt(2.0f * a) * vRel * std::exp(-a * vRel * vRel + 0.5f);
                                fKin += bowAmp * stribeck * 0.35f;
                            }
                            if (p.wakeGain > 1.0e-6f) {
                                const float speedScale = std::min(speed * 4.2f, 2.2f);
                                const float dirDot = (dxE * p.excVx + dyE * p.excVy) / (speed + 1.0e-6f);
                                const float wakePulse = (0.55f + 0.45f * std::clamp(dirDot * 0.6f, -1.0f, 1.0f)) *
                                                        (0.45f + p.grainScale * grain);
                                fKin += p.wakeGain * speedScale * wakePulse;
                            }
                        }
                        fExt += g * (p.audioIn + fKin);
                    }
                    if (hasAudioR) {
                        const float rd2 = dxE * dxE + rdy * rdy;
                        if (rd2 < 36.0f)
                            fExt += std::exp(-rd2 * p.excRadiusSq) * p.audioInR;
                    }

                    const float rhs =
                        2.0f * uC - (1.0f - sTot) * uP + nlDivForce - p.muSq * biharm + kvDamp + buckle + fExt;
                    const float nextVal = rhs / (1.0f + sTot + kWall);
                    uNext[idx] = std::isfinite(nextVal) ? std::clamp(nextVal, -8.0f, 8.0f) : 0.0f;
                }
            }
            ++phase_;
        }
    }

  private:
    float sampleBicubic(const float* field, float px, float py) const noexcept HBA_NONBLOCKING {
        const int n = gridN_;
        const float cx = std::clamp(px, 2.0f, static_cast<float>(n - 3));
        const float cy = std::clamp(py, 2.0f, static_cast<float>(n - 3));
        const int ix = static_cast<int>(std::floor(cx));
        const int iy = static_cast<int>(std::floor(cy));
        const float tx = cx - static_cast<float>(ix);
        const float ty = cy - static_cast<float>(iy);
        float rows[4];
        for (int j = 0; j < 4; ++j) {
            const int base = (iy - 1 + j) * n + (ix - 1);
            rows[j] = catmullRom(field[base], field[base + 1], field[base + 2], field[base + 3], tx);
        }
        return catmullRom(rows[0], rows[1], rows[2], rows[3], ty);
    }

    int gridN_ = 64;
    std::vector<float> u0_;
    std::vector<float> u1_;
    std::vector<float> u2_;
    std::uint32_t phase_ = 0;
};

} // namespace wk
