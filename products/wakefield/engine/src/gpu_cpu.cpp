// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "wk/gpu_backend.h"

#include <chrono>

namespace wk {

namespace {

class CpuComputeBackend final : public GpuComputeBackend {
  public:
    bool prepare(int gridN, int /*maxBatch*/) override {
        solver_.prepare(gridN);
        return true;
    }

    void clear() override { solver_.clear(); }

    void processBatch(BatchJob& job) override { processBatch(job, nullptr); }

    void processBatch(BatchJob& job, const std::atomic<bool>* cancel) override {
        const auto t0 = std::chrono::steady_clock::now();
        if (job.clearBefore)
            solver_.clear();
        solver_.processBatch(job.params.data(), job.count, job.outL.data(), job.outR.data(), cancel);
        if (cancel != nullptr && cancel->load(std::memory_order_relaxed))
            return;
        downsampleFieldToVis(solver_.currentField(), solver_.gridN(), job.visField);
        job.backend = ComputeBackend::cpu;
        const auto t1 = std::chrono::steady_clock::now();
        job.gpuBlockUs = static_cast<float>(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }

    ComputeBackend kind() const noexcept override { return ComputeBackend::cpu; }
    std::string deviceName() const override { return "CPU Reference"; }
    bool isHardwareGpu() const noexcept override { return false; }

  private:
    CpuWavefieldSolver solver_;
};

} // namespace

std::unique_ptr<GpuComputeBackend> createCpuComputeBackend() { return std::make_unique<CpuComputeBackend>(); }

} // namespace wk
