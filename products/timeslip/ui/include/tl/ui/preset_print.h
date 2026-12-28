// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Canonical spectral fingerprint job for Timeslip's preset library (shared by FakeModel and PluginModel).
#pragma once

#include "tl/engine.h"
#include "tl/preset.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace tl::ui {

inline bool presetPrintJob(const Preset& preset, std::uint64_t& key, std::function<std::array<float, 24>()>& job) {
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr double kBpm = 128.0;
        constexpr int kFrames = 16384;
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kFrames, kRate, kBpm);
        std::vector<float> L(kFrames), R(kFrames);
        for (int i = 0; i < kFrames; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            L[ui] = audio[ui * 2];
            R[ui] = audio[ui * 2 + 1];
        }
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, 2);
        engine->setModCurves(preset.curves);
        engine->setRoutes(preset.routes);
        engine->setSlots(preset.slots);

        Params p = preset.params;
        // Preview the active slot even for Hold/Latch/One-Shot presets so their library print reflects the sound.
        p[ParamId::playMode] = 0.0f;
        const double qps = kBpm / (60.0 * kRate);
        for (int off = 0; off < kFrames; off += 256) {
            const int n = std::min(256, kFrames - off);
            engine->process(p, {kBpm, qps * static_cast<double>(off), true}, L.data() + off, R.data() + off, n);
        }
        return hba::kit::measurePrint(L, R, kRate, hba::kit::PrintFrom::end);
    };
    return true;
}

} // namespace tl::ui
