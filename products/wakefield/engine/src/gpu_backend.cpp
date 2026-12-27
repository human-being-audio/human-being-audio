// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/gpu_backend.h"

namespace wk {

std::unique_ptr<GpuComputeBackend> createComputeBackend(bool forceCpu) {
    if (!forceCpu) {
#if defined(__APPLE__)
        if (auto metal = createMetalComputeBackend())
            return metal;
#elif defined(_WIN32)
        if (auto d3d = createD3D11ComputeBackend())
            return d3d;
#elif defined(__linux__)
        if (auto vk = createVulkanComputeBackend())
            return vk;
#endif
    }
    return createCpuComputeBackend();
}

} // namespace wk
