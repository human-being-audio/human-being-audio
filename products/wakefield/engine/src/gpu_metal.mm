// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// macOS / Apple Silicon Metal 3.1 GPU compute backend for Wakefield.
// Compiles embedded MSL source on init (zero build-time xcrun metal dependency).
#import "wk/gpu_backend.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

namespace wk {

namespace {

static const char* kWavefieldMsl = R"MSL(
#include <metal_stdlib>
using namespace metal;

struct StepParams {
    float lambda0Sq;
    float lambdaHeadroom;
    float muSq;
    float betaNonlinear;

    float buckleGain;
    float sigma0;
    float sigma1;
    float nlDamp;

    float excX;
    float excY;
    float excVx;
    float excVy;

    float audioIn;
    float audioInR;
    float bowGain;
    float wakeGain;

    float pickLX;
    float pickLY;
    float pickRX;
    float pickRY;

    float clampPos;
    float clampStiff;
    float clampDamp;
    float pickupVelBlend;

    float floquetDepth;
    float floquetPhase;
    float floquetOrder;
    float tensionWarp;

    uint clampShape;
    uint edgeAbsorb;
    float excRadiusSq;
    float grainScale;
};

struct DispatchConstants {
    uint gridN;
    uint stepOffset;
    uint numSteps;
    uint bufPhase;
};

inline float smoothstep01(float edge0, float edge1, float x) {
    float t = clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float computeWallMask(float fx, float fy, float N, constant StepParams& p) {
    if (p.clampShape == 0u || (p.clampStiff <= 1e-6f && p.clampDamp <= 1e-6f)) return 0.0f;
    float nx = fx / N;
    float ny = fy / N;
    if (p.clampShape == 1u) {
        float barX = clamp(p.clampPos, 0.14f, 0.96f) * N;
        return smoothstep01(barX - 1.5f, barX + 1.5f, fx);
    } else if (p.clampShape == 2u) {
        float dx = nx - 0.5f;
        float dy = ny - 0.5f;
        float r = sqrt(dx * dx + dy * dy);
        float rInner = clamp(p.clampPos, 0.04f, 0.42f);
        float innerMask = 1.0f - smoothstep01(rInner - 0.018f, rInner + 0.018f, r);
        float outerMask = smoothstep01(0.455f, 0.485f, r);
        return max(innerMask, outerMask);
    } else if (p.clampShape == 3u) {
        float dy = ny - 0.5f;
        float curve = 0.75f * dy * dy;
        float leftMirrorX = (0.14f + 0.20f * clamp(p.clampPos, 0.0f, 1.0f)) + curve;
        float rightMirrorX = (0.90f - 0.16f * clamp(p.clampPos, 0.0f, 1.0f)) - 0.55f * curve;
        float mL = 1.0f - smoothstep01(leftMirrorX - 0.020f, leftMirrorX + 0.020f, nx);
        float mR = smoothstep01(rightMirrorX - 0.020f, rightMirrorX + 0.020f, nx);
        return max(mL, mR);
    } else if (p.clampShape == 4u) {
        float wallX = clamp(p.clampPos, 0.20f, 0.80f) * N;
        float xBand = 1.0f - smoothstep01(1.2f, 3.0f, abs(fx - wallX));
        float slit1 = 1.0f - smoothstep01(0.035f, 0.065f, abs(ny - 0.34f));
        float slit2 = 1.0f - smoothstep01(0.035f, 0.065f, abs(ny - 0.66f));
        return xBand * (1.0f - max(slit1, slit2));
    }
    return 0.0f;
}

inline float surfaceGrain(float x, float y) {
    return 0.50f * sin(x * 1.73f + y * 0.91f)
         + 0.32f * cos(x * 2.89f - y * 2.41f)
         + 0.18f * sin(x * 5.17f + y * 4.63f);
}

inline float edgeFlux(float du, float invLenSq, float midX, float midY, float halfN, constant StepParams& p) {
    float s = du * du * invLenSq;
    float arg = p.betaNonlinear * s + p.tensionWarp;
    float lamSq = p.lambda0Sq + p.lambdaHeadroom * (arg / (1.0f + arg));
    if (p.floquetDepth > 1e-6f) {
        float theta = atan2(midY - halfN, midX - halfN);
        lamSq *= (1.0f + p.floquetDepth * cos(p.floquetOrder * theta - p.floquetPhase));
    }
    return lamSq * du;
}

inline float computeExciterForce(float fx, float fy, float velLocal, float N, constant StepParams& p) {
    float dx = fx - p.excX;
    float dy = fy - p.excY;
    float d2 = dx * dx + dy * dy;
    float force = 0.0f;
    if (d2 < 36.0f) {
        float g = exp(-d2 * p.excRadiusSq);
        float speed = sqrt(p.excVx * p.excVx + p.excVy * p.excVy);
        float fKinetic = 0.0f;
        if (speed > 1e-5f) {
            if (p.bowGain > 1e-6f) {
                float bowAmp = p.bowGain * (speed / (speed + 0.035f));
                float vBow = clamp(speed * 1.8f, 0.0f, 0.65f);
                float vRel = vBow - velLocal;
                float a = 24.0f;
                float stribeck = sqrt(2.0f * a) * vRel * exp(-a * vRel * vRel + 0.5f);
                fKinetic += bowAmp * stribeck * 0.35f;
            }
            if (p.wakeGain > 1e-6f) {
                float grain = surfaceGrain(p.excX, p.excY);
                float speedScale = min(speed * 4.2f, 2.2f);
                float dirDot = (dx * p.excVx + dy * p.excVy) / (speed + 1e-6f);
                float wakePulse = (0.55f + 0.45f * clamp(dirDot * 0.6f, -1.0f, 1.0f)) *
                                  (0.45f + p.grainScale * grain);
                fKinetic += p.wakeGain * speedScale * wakePulse;
            }
        }
        force += g * (p.audioIn + fKinetic);
    }
    if (abs(p.audioInR) > 1e-7f) {
        float rdx = fx - p.excX;
        float rdy = fy - (N - 1.0f - p.excY);
        float rd2 = rdx * rdx + rdy * rdy;
        if (rd2 < 36.0f) force += exp(-rd2 * p.excRadiusSq) * p.audioInR;
    }
    return force;
}

inline float pdeUpdateCell(
    int gx, int gy, int N,
    float uC, float uPrev,
    float uL, float uR, float uD, float uU,
    float uDL, float uDR, float uUL, float uUR,
    float uLL, float uRR, float uDD, float uUU,
    float pL, float pR, float pD, float pU,
    constant StepParams& p
) {
    if (gx <= 0 || gx >= N - 1 || gy <= 0 || gy >= N - 1) return 0.0f;
    float Nf = float(N);
    float halfN = 0.5f * Nf;
    float fx = float(gx);
    float fy = float(gy);

    float lap5 = (uL + uR + uD + uU) - 4.0f * uC;
    float biharm = 0.0f;
    if (p.muSq > 1e-9f) {
        if (gx <= 1 || gx >= N - 2 || gy <= 1 || gy >= N - 2) return 0.0f;
        biharm = 20.0f * uC - 8.0f * (uL + uR + uD + uU) + 2.0f * (uDL + uDR + uUL + uUR)
               + (uLL + uRR + uDD + uUU);
    }

    float fluxCard = edgeFlux(uL - uC, 1.0f, fx - 0.5f, fy, halfN, p)
                   + edgeFlux(uR - uC, 1.0f, fx + 0.5f, fy, halfN, p)
                   + edgeFlux(uD - uC, 1.0f, fx, fy - 0.5f, halfN, p)
                   + edgeFlux(uU - uC, 1.0f, fx, fy + 0.5f, halfN, p);
    float fluxDiag = edgeFlux(uDL - uC, 0.5f, fx - 0.5f, fy - 0.5f, halfN, p)
                   + edgeFlux(uDR - uC, 0.5f, fx + 0.5f, fy - 0.5f, halfN, p)
                   + edgeFlux(uUL - uC, 0.5f, fx - 0.5f, fy + 0.5f, halfN, p)
                   + edgeFlux(uUR - uC, 0.5f, fx + 0.5f, fy + 0.5f, halfN, p);
    float nlDivForce = (4.0f / 6.0f) * fluxCard + (1.0f / 6.0f) * fluxDiag;

    float vC = uC - uPrev;
    float lap5Prev = (pL + pR + pD + pU) - 4.0f * uPrev;
    float kvDamp = 2.0f * p.sigma1 * (lap5 - lap5Prev);

    float buckle = 0.0f;
    if (p.buckleGain > 1e-6f) {
        float u2 = 4.0f * uC * uC;
        buckle = -p.buckleGain * (u2 / (1.0f + u2)) * uC;
    }

    float wallM = computeWallMask(fx, fy, Nf, p);
    float kWall = p.clampStiff * wallM;
    float sWall = p.clampDamp * wallM;

    float sEdge = 0.0f;
    if (p.edgeAbsorb != 0u) {
        float distEdge = min(min(fx, Nf - 1.0f - fx), min(fy, Nf - 1.0f - fy));
        float sponge = 1.0f - smoothstep01(1.0f, 6.0f, distEdge);
        sEdge = 0.085f * sponge * sponge;
    }

    float v2 = vC * vC;
    float sNl = p.nlDamp * (v2 / (0.04f + v2));
    float sTot = p.sigma0 + sWall + sEdge + sNl;

    float fExt = computeExciterForce(fx, fy, vC, Nf, p);
    float rhs = 2.0f * uC - (1.0f - sTot) * uPrev + nlDivForce - p.muSq * biharm + kvDamp + buckle + fExt;
    float uNext = rhs / (1.0f + sTot + kWall);
    return isfinite(uNext) ? clamp(uNext, -8.0f, 8.0f) : 0.0f;
}

inline float catmullRom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t
                 + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

inline float sampleBicubicGlobal(device const float* field, int N, float px, float py) {
    float cx = clamp(px, 2.0f, float(N - 3));
    float cy = clamp(py, 2.0f, float(N - 3));
    int ix = int(floor(cx));
    int iy = int(floor(cy));
    float tx = cx - float(ix);
    float ty = cy - float(iy);
    float rows[4];
    for (int j = 0; j < 4; ++j) {
        int base = (iy - 1 + j) * N + (ix - 1);
        rows[j] = catmullRom(field[base], field[base + 1], field[base + 2], field[base + 3], tx);
    }
    return catmullRom(rows[0], rows[1], rows[2], rows[3], ty);
}

inline float rdGlobal(device const float* buf, int N, int x, int y) {
    return buf[clamp(y, 0, N - 1) * N + clamp(x, 0, N - 1)];
}

kernel void wavefield_step_single(
    device float* u0                  [[buffer(0)]],
    device float* u1                  [[buffer(1)]],
    device float* u2                  [[buffer(2)]],
    constant StepParams* params       [[buffer(3)]],
    device float* outL                [[buffer(4)]],
    device float* outR                [[buffer(5)]],
    constant DispatchConstants& dc    [[buffer(6)]],
    uint2 gid                         [[thread_position_in_grid]]
) {
    int N = int(dc.gridN);
    int gx = int(gid.x);
    int gy = int(gid.y);
    if (gx >= N || gy >= N) return;

    uint phase = dc.bufPhase % 3u;
    device float* uPrevBuf = (phase == 0u) ? u0 : ((phase == 1u) ? u1 : u2);
    device float* uCurrBuf = (phase == 0u) ? u1 : ((phase == 1u) ? u2 : u0);
    device float* uNextBuf = (phase == 0u) ? u2 : ((phase == 1u) ? u0 : u1);

    constant StepParams& p = params[dc.stepOffset];
    int idx = gy * N + gx;

    float uNext = pdeUpdateCell(
        gx, gy, N,
        uCurrBuf[idx], uPrevBuf[idx],
        rdGlobal(uCurrBuf, N, gx - 1, gy), rdGlobal(uCurrBuf, N, gx + 1, gy),
        rdGlobal(uCurrBuf, N, gx, gy - 1), rdGlobal(uCurrBuf, N, gx, gy + 1),
        rdGlobal(uCurrBuf, N, gx - 1, gy - 1), rdGlobal(uCurrBuf, N, gx + 1, gy - 1),
        rdGlobal(uCurrBuf, N, gx - 1, gy + 1), rdGlobal(uCurrBuf, N, gx + 1, gy + 1),
        rdGlobal(uCurrBuf, N, gx - 2, gy), rdGlobal(uCurrBuf, N, gx + 2, gy),
        rdGlobal(uCurrBuf, N, gx, gy - 2), rdGlobal(uCurrBuf, N, gx, gy + 2),
        rdGlobal(uPrevBuf, N, gx - 1, gy), rdGlobal(uPrevBuf, N, gx + 1, gy),
        rdGlobal(uPrevBuf, N, gx, gy - 1), rdGlobal(uPrevBuf, N, gx, gy + 1),
        p
    );
    uNextBuf[idx] = uNext;

    if (gx == 0 && gy == 0) {
        float pLc = sampleBicubicGlobal(uCurrBuf, N, p.pickLX, p.pickLY);
        float pLp = sampleBicubicGlobal(uPrevBuf, N, p.pickLX, p.pickLY);
        float pRc = sampleBicubicGlobal(uCurrBuf, N, p.pickRX, p.pickRY);
        float pRp = sampleBicubicGlobal(uPrevBuf, N, p.pickRX, p.pickRY);
        float velW = 2.8f * p.pickupVelBlend;
        float posW = 0.45f * (1.0f - p.pickupVelBlend) + 0.12f * p.pickupVelBlend;
        outL[dc.stepOffset] = velW * (pLc - pLp) + posW * pLc;
        outR[dc.stepOffset] = velW * (pRc - pRp) + posW * pRc;
    }
}
)MSL";

struct SharedMetalPipeline {
    id<MTLDevice> device = nil;
    id<MTLComputePipelineState> pso = nil;
    std::string name;
};

const SharedMetalPipeline& sharedMetalPipeline() {
    static std::once_flag once;
    static SharedMetalPipeline shared;
    std::call_once(once, []() {
        @autoreleasepool {
            shared.device = MTLCreateSystemDefaultDevice();
            if (!shared.device)
                return;
            shared.name = [[shared.device name] UTF8String];
            NSError* err = nil;
            MTLCompileOptions* opts = [[MTLCompileOptions alloc] init];
            NSString* src = [NSString stringWithUTF8String:kWavefieldMsl];
            id<MTLLibrary> lib = [shared.device newLibraryWithSource:src options:opts error:&err];
            if (!lib)
                return;
            id<MTLFunction> fn = [lib newFunctionWithName:@"wavefield_step_single"];
            if (!fn)
                return;
            shared.pso = [shared.device newComputePipelineStateWithFunction:fn error:&err];
        }
    });
    return shared;
}

class MetalComputeBackend final : public GpuComputeBackend {
  public:
    MetalComputeBackend() {
        @autoreleasepool {
            const auto& shared = sharedMetalPipeline();
            if (!shared.device || !shared.pso)
                return;
            device_ = shared.device;
            pso_ = shared.pso;
            name_ = shared.name;
            queue_ = [device_ newCommandQueue];
            valid_ = (queue_ != nil);
        }
    }

    bool isValid() const noexcept { return valid_; }

    bool prepare(int gridN, int maxBatch) override {
        if (!valid_)
            return false;
        const int clampedN = std::clamp(gridN, 32, 256);
        const int clampedBatch = std::max(1, maxBatch);
        if (clampedN == gridN_ && clampedBatch <= maxBatch_ && uBuf_[0]) {
            clear();
            return true;
        }
        @autoreleasepool {
            gridN_ = clampedN;
            maxBatch_ = clampedBatch;
            const std::size_t bytes =
                static_cast<std::size_t>(gridN_) * static_cast<std::size_t>(gridN_) * sizeof(float);
            for (int i = 0; i < 3; ++i) {
                uBuf_[i] = [device_ newBufferWithLength:bytes options:MTLResourceStorageModeShared];
                if (!uBuf_[i])
                    return false;
            }
            paramsBuf_ = [device_ newBufferWithLength:static_cast<std::size_t>(maxBatch_) * sizeof(StepParams)
                                              options:MTLResourceStorageModeShared];
            outLBuf_ = [device_ newBufferWithLength:static_cast<std::size_t>(maxBatch_) * sizeof(float)
                                            options:MTLResourceStorageModeShared];
            outRBuf_ = [device_ newBufferWithLength:static_cast<std::size_t>(maxBatch_) * sizeof(float)
                                            options:MTLResourceStorageModeShared];
            if (!paramsBuf_ || !outLBuf_ || !outRBuf_)
                return false;
            clear();
            return true;
        }
    }

    void clear() override {
        if (!valid_ || !uBuf_[0])
            return;
        const std::size_t bytes = static_cast<std::size_t>(gridN_) * static_cast<std::size_t>(gridN_) * sizeof(float);
        for (int i = 0; i < 3; ++i)
            std::memset([uBuf_[i] contents], 0, bytes);
        phase_ = 0;
    }

    void processBatch(BatchJob& job) override {
        if (!valid_)
            return;
        if (job.gridN != gridN_)
            prepare(job.gridN, std::max(maxBatch_, job.count));
        if (job.clearBefore)
            clear();

        @autoreleasepool {
            const auto t0 = std::chrono::steady_clock::now();
            const std::uint32_t count = static_cast<std::uint32_t>(std::min(job.count, maxBatch_));
            const std::uint32_t n = static_cast<std::uint32_t>(gridN_);
            std::memcpy([paramsBuf_ contents], job.params.data(), static_cast<std::size_t>(count) * sizeof(StepParams));

            id<MTLCommandBuffer> cb = [queue_ commandBuffer];
            id<MTLComputeCommandEncoder> enc = [cb computeCommandEncoder];
            [enc setComputePipelineState:pso_];
            [enc setBuffer:uBuf_[0] offset:0 atIndex:0];
            [enc setBuffer:uBuf_[1] offset:0 atIndex:1];
            [enc setBuffer:uBuf_[2] offset:0 atIndex:2];
            [enc setBuffer:paramsBuf_ offset:0 atIndex:3];
            [enc setBuffer:outLBuf_ offset:0 atIndex:4];
            [enc setBuffer:outRBuf_ offset:0 atIndex:5];

            const MTLSize tg = MTLSizeMake(16, 16, 1);
            const MTLSize grid = MTLSizeMake(n, n, 1);
            for (std::uint32_t s = 0; s < count; ++s) {
                DispatchConstants dc{n, s, 1u, phase_ % 3u};
                [enc setBytes:&dc length:sizeof(dc) atIndex:6];
                [enc dispatchThreads:grid threadsPerThreadgroup:tg];
                phase_ = (phase_ + 1u) % 3u;
            }
            [enc endEncoding];
            [cb commit];
            [cb waitUntilCompleted];

            std::memcpy(job.outL.data(), [outLBuf_ contents], static_cast<std::size_t>(count) * sizeof(float));
            std::memcpy(job.outR.data(), [outRBuf_ contents], static_cast<std::size_t>(count) * sizeof(float));

            const float* curr = static_cast<const float*>([uBuf_[(phase_ + 1u) % 3u] contents]);
            downsampleFieldToVis(curr, gridN_, job.visField);
            job.backend = ComputeBackend::metal;
            const auto t1 = std::chrono::steady_clock::now();
            job.gpuBlockUs = static_cast<float>(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
    }

    ComputeBackend kind() const noexcept override { return ComputeBackend::metal; }
    std::string deviceName() const override { return name_; }
    bool isHardwareGpu() const noexcept override { return true; }

  private:
    id<MTLDevice> device_ = nil;
    id<MTLCommandQueue> queue_ = nil;
    id<MTLComputePipelineState> pso_ = nil;
    id<MTLBuffer> uBuf_[3] = {nil, nil, nil};
    id<MTLBuffer> paramsBuf_ = nil;
    id<MTLBuffer> outLBuf_ = nil;
    id<MTLBuffer> outRBuf_ = nil;
    int gridN_ = 0;
    int maxBatch_ = kGpuBatchSize;
    std::uint32_t phase_ = 0;
    std::string name_;
    bool valid_ = false;
};

} // namespace

std::unique_ptr<GpuComputeBackend> createMetalComputeBackend() {
    auto b = std::make_unique<MetalComputeBackend>();
    return b->isValid() ? std::move(b) : nullptr;
}

} // namespace wk
