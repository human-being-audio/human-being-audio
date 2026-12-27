// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Canonical spectral fingerprint job for Wakefield's preset library (shared by FakeModel and PluginModel).
#pragma once

#include "wk/engine.h"
#include "wk/preset.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wk::ui {

inline bool presetPrintJob(const Preset& preset, std::uint64_t& key, std::function<std::array<float, 24>()>& job) {
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kFrames = 4096;
        constexpr int kPrintGrid = 32;
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kFrames, kRate, 128.0);
        std::vector<float> outL(kFrames), outR(kFrames);
        for (int i = 0; i < kFrames; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            outL[ui] = audio[ui * 2];
            outR[ui] = audio[ui * 2 + 1];
        }
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kGpuBatchSize, kPrintGrid);
        engine->setExecutionMode(ExecutionMode::syncCpu);
        engine->setModCurves(preset.curves);
        engine->setRoutes(preset.routes);
        engine->triggerStrike(1.6f);
        for (int off = 0; off < kFrames; off += kGpuBatchSize)
            engine->process(preset.params, {128.0, (128.0 / 60.0) * off / kRate, true}, outL.data() + off,
                            outR.data() + off, kGpuBatchSize);
        return hba::kit::measurePrint(outL, outR, kRate, hba::kit::PrintFrom::start);
    };
    return true;
}

} // namespace wk::ui
