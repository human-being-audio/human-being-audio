// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cross-platform GPU compute backend interface (Metal on macOS, Direct3D 11 on Windows, Vulkan on Linux, CPU
// reference).
#pragma once

#include "wk/engine.h"
#include "wk/wavefield_math.h"

#include <atomic>
#include <memory>
#include <string>

namespace wk {

class GpuComputeBackend {
  public:
    virtual ~GpuComputeBackend() = default;

    virtual bool prepare(int gridN, int maxBatch) = 0;
    virtual void clear() = 0;
    virtual void processBatch(BatchJob& job) = 0;
    virtual void processBatch(BatchJob& job, const std::atomic<bool>* /*cancel*/) { processBatch(job); }

    virtual ComputeBackend kind() const noexcept = 0;
    virtual std::string deviceName() const = 0;
    virtual bool isHardwareGpu() const noexcept = 0;
};

// Creates the preferred backend: Auto GPU tries native Metal / D3D11 / Vulkan first, falling back to CPU.
std::unique_ptr<GpuComputeBackend> createComputeBackend(bool forceCpu = false);
std::unique_ptr<GpuComputeBackend> createCpuComputeBackend();

#if defined(__APPLE__)
std::unique_ptr<GpuComputeBackend> createMetalComputeBackend();
#elif defined(_WIN32)
std::unique_ptr<GpuComputeBackend> createD3D11ComputeBackend();
#elif defined(__linux__)
std::unique_ptr<GpuComputeBackend> createVulkanComputeBackend();
#endif

} // namespace wk
