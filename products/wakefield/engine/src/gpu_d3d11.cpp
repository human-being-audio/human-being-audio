// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Windows Direct3D 11 Compute Shader (cs_5_0) GPU backend for Wakefield (hardware GPU preferred, WARP fallback).
#include "wk/gpu_backend.h"

#define NOMINMAX
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

namespace wk {

namespace {

using Microsoft::WRL::ComPtr;

static const char* kWavefieldHlsl = R"HLSL(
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

cbuffer DispatchCB : register(b0) {
    uint gridN;
    uint stepOffset;
    uint numSteps;
    uint bufPhase;
};

StructuredBuffer<float> uPrevBuf : register(t0);
StructuredBuffer<float> uCurrBuf : register(t1);
StructuredBuffer<StepParams> paramsBuf : register(t2);

RWStructuredBuffer<float> uNextBuf : register(u0);
RWStructuredBuffer<float> outLBuf : register(u1);
RWStructuredBuffer<float> outRBuf : register(u2);

float smoothstep01(float edge0, float edge1, float x) {
    float t = saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

float computeWallMask(float fx, float fy, float N, StepParams p) {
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

float surfaceGrain(float x, float y) {
    return 0.50f * sin(x * 1.73f + y * 0.91f)
         + 0.32f * cos(x * 2.89f - y * 2.41f)
         + 0.18f * sin(x * 5.17f + y * 4.63f);
}

float edgeFlux(float du, float invLenSq, float midX, float midY, float halfN, StepParams p) {
    float s = du * du * invLenSq;
    float arg = p.betaNonlinear * s + p.tensionWarp;
    float lamSq = p.lambda0Sq + p.lambdaHeadroom * (arg / (1.0f + arg));
    if (p.floquetDepth > 1e-6f) {
        float theta = atan2(midY - halfN, midX - halfN);
        lamSq *= (1.0f + p.floquetDepth * cos(p.floquetOrder * theta - p.floquetPhase));
    }
    return lamSq * du;
}

float catmullRom(float p0, float p1, float p2, float p3, float t) {
    float t2 = t * t;
    float t3 = t2 * t;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * t
                 + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2
                 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

float sampleBicubicCurr(int N, float px, float py) {
    float cx = clamp(px, 2.0f, float(N - 3));
    float cy = clamp(py, 2.0f, float(N - 3));
    int ix = int(floor(cx));
    int iy = int(floor(cy));
    float tx = cx - float(ix);
    float ty = cy - float(iy);
    float rows[4];
    [unroll]
    for (int j = 0; j < 4; ++j) {
        int base = (iy - 1 + j) * N + (ix - 1);
        rows[j] = catmullRom(uCurrBuf[base], uCurrBuf[base + 1], uCurrBuf[base + 2], uCurrBuf[base + 3], tx);
    }
    return catmullRom(rows[0], rows[1], rows[2], rows[3], ty);
}

float sampleBicubicPrev(int N, float px, float py) {
    float cx = clamp(px, 2.0f, float(N - 3));
    float cy = clamp(py, 2.0f, float(N - 3));
    int ix = int(floor(cx));
    int iy = int(floor(cy));
    float tx = cx - float(ix);
    float ty = cy - float(iy);
    float rows[4];
    [unroll]
    for (int j = 0; j < 4; ++j) {
        int base = (iy - 1 + j) * N + (ix - 1);
        rows[j] = catmullRom(uPrevBuf[base], uPrevBuf[base + 1], uPrevBuf[base + 2], uPrevBuf[base + 3], tx);
    }
    return catmullRom(rows[0], rows[1], rows[2], rows[3], ty);
}

float rdCurr(int N, int x, int y) { return uCurrBuf[clamp(y, 0, N - 1) * N + clamp(x, 0, N - 1)]; }
float rdPrev(int N, int x, int y) { return uPrevBuf[clamp(y, 0, N - 1) * N + clamp(x, 0, N - 1)]; }

[numthreads(16, 16, 1)]
void CSMain(uint3 gid : SV_DispatchThreadID) {
    int N = int(gridN);
    int gx = int(gid.x);
    int gy = int(gid.y);
    if (gx >= N || gy >= N) return;

    StepParams p = paramsBuf[stepOffset];
    int idx = gy * N + gx;

    if (gx == 0 && gy == 0) {
        float pLc = sampleBicubicCurr(N, p.pickLX, p.pickLY);
        float pLp = sampleBicubicPrev(N, p.pickLX, p.pickLY);
        float pRc = sampleBicubicCurr(N, p.pickRX, p.pickRY);
        float pRp = sampleBicubicPrev(N, p.pickRX, p.pickRY);
        float velW = 2.8f * p.pickupVelBlend;
        float posW = 0.45f * (1.0f - p.pickupVelBlend) + 0.12f * p.pickupVelBlend;
        outLBuf[stepOffset] = velW * (pLc - pLp) + posW * pLc;
        outRBuf[stepOffset] = velW * (pRc - pRp) + posW * pRc;
    }

    if (gx <= 0 || gx >= N - 1 || gy <= 0 || gy >= N - 1) {
        uNextBuf[idx] = 0.0f;
        return;
    }
    if (p.muSq > 1e-9f && (gx <= 1 || gx >= N - 2 || gy <= 1 || gy >= N - 2)) {
        uNextBuf[idx] = 0.0f;
        return;
    }

    float Nf = float(N);
    float halfN = 0.5f * Nf;
    float fx = float(gx);
    float fy = float(gy);

    float uC = uCurrBuf[idx];
    float uP = uPrevBuf[idx];
    float uL = uCurrBuf[idx - 1];
    float uR = uCurrBuf[idx + 1];
    float uD = uCurrBuf[idx - N];
    float uU = uCurrBuf[idx + N];
    float uDL = uCurrBuf[idx - N - 1];
    float uDR = uCurrBuf[idx - N + 1];
    float uUL = uCurrBuf[idx + N - 1];
    float uUR = uCurrBuf[idx + N + 1];

    float lap5 = (uL + uR + uD + uU) - 4.0f * uC;
    float biharm = 0.0f;
    if (p.muSq > 1e-9f) {
        biharm = 20.0f * uC - 8.0f * (uL + uR + uD + uU) + 2.0f * (uDL + uDR + uUL + uUR)
               + (rdCurr(N, gx - 2, gy) + rdCurr(N, gx + 2, gy) + rdCurr(N, gx, gy - 2) + rdCurr(N, gx, gy + 2));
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

    float vC = uC - uP;
    float lap5Prev = (rdPrev(N, gx - 1, gy) + rdPrev(N, gx + 1, gy) + rdPrev(N, gx, gy - 1) + rdPrev(N, gx, gy + 1)) - 4.0f * uP;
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

    float fExt = 0.0f;
    float dx = fx - p.excX;
    float dy = fy - p.excY;
    float d2 = dx * dx + dy * dy;
    if (d2 < 36.0f) {
        float g = exp(-d2 * p.excRadiusSq);
        float speed = sqrt(p.excVx * p.excVx + p.excVy * p.excVy);
        float fKin = 0.0f;
        if (speed > 1e-5f) {
            if (p.bowGain > 1e-6f) {
                float bowAmp = p.bowGain * (speed / (speed + 0.035f));
                float vBow = clamp(speed * 1.8f, 0.0f, 0.65f);
                float vRel = vBow - vC;
                float a = 24.0f;
                float stribeck = sqrt(2.0f * a) * vRel * exp(-a * vRel * vRel + 0.5f);
                fKin += bowAmp * stribeck * 0.35f;
            }
            if (p.wakeGain > 1e-6f) {
                float grain = surfaceGrain(p.excX, p.excY);
                float speedScale = min(speed * 4.2f, 2.2f);
                float dirDot = (dx * p.excVx + dy * p.excVy) / (speed + 1e-6f);
                float wakePulse = (0.55f + 0.45f * clamp(dirDot * 0.6f, -1.0f, 1.0f)) *
                                  (0.45f + p.grainScale * grain);
                fKin += p.wakeGain * speedScale * wakePulse;
            }
        }
        fExt += g * (p.audioIn + fKin);
    }
    if (abs(p.audioInR) > 1e-7f) {
        float rdx = fx - p.excX;
        float rdy = fy - (Nf - 1.0f - p.excY);
        float rd2 = rdx * rdx + rdy * rdy;
        if (rd2 < 36.0f) fExt += exp(-rd2 * p.excRadiusSq) * p.audioInR;
    }

    float rhs = 2.0f * uC - (1.0f - sTot) * uP + nlDivForce - p.muSq * biharm + kvDamp + buckle + fExt;
    float uNext = rhs / (1.0f + sTot + kWall);
    uNextBuf[idx] = isfinite(uNext) ? clamp(uNext, -8.0f, 8.0f) : 0.0f;
}
)HLSL";

const std::vector<std::uint8_t>& compiledWavefieldBytecode() {
    static std::once_flag once;
    static std::vector<std::uint8_t> bytecode;
    std::call_once(once, []() {
        ComPtr<ID3DBlob> blob, errBlob;
        const HRESULT hr = D3DCompile(kWavefieldHlsl, std::strlen(kWavefieldHlsl), "wavefield.hlsl", nullptr, nullptr,
                                      "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errBlob);
        if (SUCCEEDED(hr) && blob && blob->GetBufferSize() > 0) {
            const auto* bytes = static_cast<const std::uint8_t*>(blob->GetBufferPointer());
            bytecode.assign(bytes, bytes + blob->GetBufferSize());
        }
    });
    return bytecode;
}

class D3D11ComputeBackend final : public GpuComputeBackend {
  public:
    D3D11ComputeBackend() {
        D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
        const HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &fl, 1, D3D11_SDK_VERSION,
                                             &dev_, nullptr, &ctx_);
        if (FAILED(hr))
            return;

        ComPtr<IDXGIDevice> dxgiDev;
        if (SUCCEEDED(dev_.As(&dxgiDev))) {
            ComPtr<IDXGIAdapter> ad;
            if (SUCCEEDED(dxgiDev->GetAdapter(&ad))) {
                DXGI_ADAPTER_DESC desc{};
                ad->GetDesc(&desc);
                if (desc.VendorId == 0x1414u && desc.DeviceId == 0x008cu)
                    return;
                char buf[256]{};
                WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, buf, sizeof(buf), nullptr, nullptr);
                name_ = buf;
            }
        }
        hardware_ = true;

        const auto& bytecode = compiledWavefieldBytecode();
        if (bytecode.empty())
            return;
        if (FAILED(dev_->CreateComputeShader(bytecode.data(), bytecode.size(), nullptr, &cs_)))
            return;

        D3D11_BUFFER_DESC cbd{};
        cbd.ByteWidth = sizeof(DispatchConstants);
        cbd.Usage = D3D11_USAGE_DYNAMIC;
        cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev_->CreateBuffer(&cbd, nullptr, &cb_)))
            return;

        valid_ = true;
    }

    bool isValid() const noexcept { return valid_; }

    bool prepare(int gridN, int maxBatch) override {
        if (!valid_)
            return false;
        const int clampedN = std::clamp(gridN, 32, 256);
        const int clampedBatch = std::max(1, maxBatch);
        if (clampedN == gridN_ && clampedBatch <= maxBatch_ && uBuf_[0] && zeroBuf_) {
            clear();
            visCounter_ = 0;
            return true;
        }
        gridN_ = clampedN;
        maxBatch_ = clampedBatch;
        const UINT cells = static_cast<UINT>(gridN_ * gridN_);
        std::vector<float> zeros(cells, 0.0f);
        D3D11_SUBRESOURCE_DATA initData{zeros.data(), 0, 0};

        for (int i = 0; i < 3; ++i) {
            D3D11_BUFFER_DESC bd{};
            bd.ByteWidth = cells * sizeof(float);
            bd.Usage = D3D11_USAGE_DEFAULT;
            bd.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
            bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            bd.StructureByteStride = sizeof(float);
            if (FAILED(dev_->CreateBuffer(&bd, &initData, &uBuf_[i])))
                return false;
            D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
            srvd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
            srvd.Format = DXGI_FORMAT_UNKNOWN;
            srvd.Buffer.NumElements = cells;
            if (FAILED(dev_->CreateShaderResourceView(uBuf_[i].Get(), &srvd, &uSrv_[i])))
                return false;
            D3D11_UNORDERED_ACCESS_VIEW_DESC uavd{};
            uavd.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            uavd.Format = DXGI_FORMAT_UNKNOWN;
            uavd.Buffer.NumElements = cells;
            if (FAILED(dev_->CreateUnorderedAccessView(uBuf_[i].Get(), &uavd, &uUav_[i])))
                return false;
        }

        D3D11_BUFFER_DESC zbd{};
        zbd.ByteWidth = cells * sizeof(float);
        zbd.Usage = D3D11_USAGE_DEFAULT;
        zbd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        zbd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        zbd.StructureByteStride = sizeof(float);
        if (FAILED(dev_->CreateBuffer(&zbd, &initData, &zeroBuf_)))
            return false;

        D3D11_BUFFER_DESC fstg{};
        fstg.ByteWidth = cells * sizeof(float);
        fstg.Usage = D3D11_USAGE_STAGING;
        fstg.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(dev_->CreateBuffer(&fstg, nullptr, &fieldStaging_)))
            return false;

        D3D11_BUFFER_DESC pbd{};
        pbd.ByteWidth = static_cast<UINT>(maxBatch_) * sizeof(StepParams);
        pbd.Usage = D3D11_USAGE_DYNAMIC;
        pbd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        pbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        pbd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        pbd.StructureByteStride = sizeof(StepParams);
        if (FAILED(dev_->CreateBuffer(&pbd, nullptr, &paramsBuf_)))
            return false;
        D3D11_SHADER_RESOURCE_VIEW_DESC psrv{};
        psrv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        psrv.Format = DXGI_FORMAT_UNKNOWN;
        psrv.Buffer.NumElements = static_cast<UINT>(maxBatch_);
        if (FAILED(dev_->CreateShaderResourceView(paramsBuf_.Get(), &psrv, &paramsSrv_)))
            return false;

        const auto makeOut = [&](ComPtr<ID3D11Buffer>& b, ComPtr<ID3D11UnorderedAccessView>& u,
                                 ComPtr<ID3D11Buffer>& stg) -> bool {
            D3D11_BUFFER_DESC obd{};
            obd.ByteWidth = static_cast<UINT>(maxBatch_) * sizeof(float);
            obd.Usage = D3D11_USAGE_DEFAULT;
            obd.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
            obd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            obd.StructureByteStride = sizeof(float);
            if (FAILED(dev_->CreateBuffer(&obd, nullptr, &b)))
                return false;
            D3D11_UNORDERED_ACCESS_VIEW_DESC ou{};
            ou.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            ou.Format = DXGI_FORMAT_UNKNOWN;
            ou.Buffer.NumElements = static_cast<UINT>(maxBatch_);
            if (FAILED(dev_->CreateUnorderedAccessView(b.Get(), &ou, &u)))
                return false;
            D3D11_BUFFER_DESC sbd{};
            sbd.ByteWidth = static_cast<UINT>(maxBatch_) * sizeof(float);
            sbd.Usage = D3D11_USAGE_STAGING;
            sbd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            return SUCCEEDED(dev_->CreateBuffer(&sbd, nullptr, &stg));
        };
        if (!makeOut(outLBuf_, outLUav_, readbackL_) || !makeOut(outRBuf_, outRUav_, readbackR_))
            return false;

        phase_ = 0;
        visCounter_ = 0;
        return true;
    }

    void clear() override {
        if (!valid_ || !uBuf_[0] || !zeroBuf_)
            return;
        ID3D11ShaderResourceView* nullSrvs[3] = {nullptr, nullptr, nullptr};
        ID3D11UnorderedAccessView* nullUavs[3] = {nullptr, nullptr, nullptr};
        ctx_->CSSetShaderResources(0, 3, nullSrvs);
        ctx_->CSSetUnorderedAccessViews(0, 3, nullUavs, nullptr);
        for (int i = 0; i < 3; ++i)
            ctx_->CopyResource(uBuf_[i].Get(), zeroBuf_.Get());
        lastVis_.fill(0);
        phase_ = 0;
    }

    void processBatch(BatchJob& job) override {
        if (!valid_)
            return;
        if (job.gridN != gridN_)
            prepare(job.gridN, std::max(maxBatch_, job.count));
        if (job.clearBefore)
            clear();

        const auto t0 = std::chrono::steady_clock::now();
        const std::uint32_t count = static_cast<std::uint32_t>(std::min(job.count, maxBatch_));
        const std::uint32_t n = static_cast<std::uint32_t>(gridN_);

        D3D11_MAPPED_SUBRESOURCE pm{};
        ctx_->Map(paramsBuf_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &pm);
        std::memcpy(pm.pData, job.params.data(), static_cast<std::size_t>(count) * sizeof(StepParams));
        ctx_->Unmap(paramsBuf_.Get(), 0);

        ctx_->CSSetShader(cs_.Get(), nullptr, 0);
        ID3D11Buffer* cbs[1] = {cb_.Get()};
        ctx_->CSSetConstantBuffers(0, 1, cbs);
        ID3D11ShaderResourceView* nullSrvs[2] = {nullptr, nullptr};
        ID3D11UnorderedAccessView* nullUav[1] = {nullptr};

        const UINT tg = (n + 15u) / 16u;
        for (std::uint32_t s = 0; s < count; ++s) {
            D3D11_MAPPED_SUBRESOURCE cm{};
            ctx_->Map(cb_.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &cm);
            DispatchConstants dc{n, s, 1u, phase_ % 3u};
            std::memcpy(cm.pData, &dc, sizeof(dc));
            ctx_->Unmap(cb_.Get(), 0);

            const std::uint32_t ph = phase_ % 3u;
            ID3D11ShaderResourceView* srvs[3] = {uSrv_[ph].Get(), uSrv_[(ph + 1u) % 3u].Get(), paramsSrv_.Get()};
            ID3D11UnorderedAccessView* uavs[3] = {uUav_[(ph + 2u) % 3u].Get(), outLUav_.Get(), outRUav_.Get()};
            ctx_->CSSetShaderResources(0, 2, nullSrvs);
            ctx_->CSSetUnorderedAccessViews(0, 3, uavs, nullptr);
            ctx_->CSSetShaderResources(0, 3, srvs);
            ctx_->Dispatch(tg, tg, 1);
            ctx_->CSSetUnorderedAccessViews(0, 1, nullUav, nullptr);
            phase_ = (phase_ + 1u) % 3u;
        }

        ctx_->CopyResource(readbackL_.Get(), outLBuf_.Get());
        ctx_->CopyResource(readbackR_.Get(), outRBuf_.Get());
        // Copy visual field every 3rd batch (~62 Hz) to keep PCIe readback minimal on discrete GPUs.
        const bool pullVis = (++visCounter_ % 3u) == 0u;
        if (pullVis)
            ctx_->CopyResource(fieldStaging_.Get(), uBuf_[(phase_ + 1u) % 3u].Get());

        D3D11_MAPPED_SUBRESOURCE rmL{}, rmR{};
        ctx_->Map(readbackL_.Get(), 0, D3D11_MAP_READ, 0, &rmL);
        std::memcpy(job.outL.data(), rmL.pData, static_cast<std::size_t>(count) * sizeof(float));
        ctx_->Unmap(readbackL_.Get(), 0);

        ctx_->Map(readbackR_.Get(), 0, D3D11_MAP_READ, 0, &rmR);
        std::memcpy(job.outR.data(), rmR.pData, static_cast<std::size_t>(count) * sizeof(float));
        ctx_->Unmap(readbackR_.Get(), 0);

        if (pullVis) {
            D3D11_MAPPED_SUBRESOURCE fm{};
            if (SUCCEEDED(ctx_->Map(fieldStaging_.Get(), 0, D3D11_MAP_READ, 0, &fm))) {
                downsampleFieldToVis(static_cast<const float*>(fm.pData), gridN_, lastVis_);
                ctx_->Unmap(fieldStaging_.Get(), 0);
            }
        }
        job.visField = lastVis_;
        job.backend = ComputeBackend::d3d11;
        const auto t1 = std::chrono::steady_clock::now();
        job.gpuBlockUs = static_cast<float>(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }

    ComputeBackend kind() const noexcept override { return ComputeBackend::d3d11; }
    std::string deviceName() const override { return name_; }
    bool isHardwareGpu() const noexcept override { return hardware_; }

  private:
    ComPtr<ID3D11Device> dev_;
    ComPtr<ID3D11DeviceContext> ctx_;
    ComPtr<ID3D11ComputeShader> cs_;
    ComPtr<ID3D11Buffer> cb_;
    ComPtr<ID3D11Buffer> uBuf_[3];
    ComPtr<ID3D11Buffer> zeroBuf_;
    ComPtr<ID3D11ShaderResourceView> uSrv_[3];
    ComPtr<ID3D11UnorderedAccessView> uUav_[3];
    ComPtr<ID3D11Buffer> fieldStaging_;
    ComPtr<ID3D11Buffer> paramsBuf_;
    ComPtr<ID3D11ShaderResourceView> paramsSrv_;
    ComPtr<ID3D11Buffer> outLBuf_, outRBuf_;
    ComPtr<ID3D11UnorderedAccessView> outLUav_, outRUav_;
    ComPtr<ID3D11Buffer> readbackL_, readbackR_;
    int gridN_ = 0;
    int maxBatch_ = kGpuBatchSize;
    std::uint32_t phase_ = 0;
    std::uint32_t visCounter_ = 0;
    std::array<std::int8_t, kVisGridSize * kVisGridSize> lastVis_{};
    std::string name_;
    bool hardware_ = false;
    bool valid_ = false;
};

} // namespace

std::unique_ptr<GpuComputeBackend> createD3D11ComputeBackend() {
    auto b = std::make_unique<D3D11ComputeBackend>();
    return b->isValid() ? std::move(b) : nullptr;
}

} // namespace wk
