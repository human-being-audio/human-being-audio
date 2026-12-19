// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "xd/engine.h"
#include "xd/preset.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <functional>
#include <memory>
#include <vector>

namespace xd::ui {

inline bool presetPrintJob(const Preset& preset, std::uint64_t& key, std::function<std::array<float, 24>()>& job) {
    key = std::hash<std::string>{}(serialisePreset(preset));
    // Half a second of the test material through the preset at 172 BPM; the print reads its settled end.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock, 2);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
        std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
        for (std::size_t i = 0; i < left.size(); ++i) {
            left[i] = audio[i * 2];
            right[i] = audio[i * 2 + 1];
        }
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}
} // namespace xd::ui
