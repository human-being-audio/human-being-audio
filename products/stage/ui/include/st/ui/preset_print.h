// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A preset's fingerprint in the library: how low, how far on average and how high it takes each of the scene's eight
// controls over two bars of the studio's bass and drums.
#pragma once

#include "st/engine.h"
#include "st/preset.h"

#include <hba/core/test_signals.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace st::ui {

inline bool presetPrintJob(const Preset& preset, std::uint64_t& key, std::function<std::array<float, 24>()>& job) {
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        constexpr double kRate = 48000.0, kBpm = 172.0;
        constexpr int kBlock = 800, kBlocks = 168; // 60 a second for 2.8 s
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        engine->noteOn(67, 0.8f);
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, kBpm);
        std::vector<float> left(static_cast<std::size_t>(kBlock)), right(left.size());
        std::array<float, 24> print{};
        for (std::size_t k = 0; k < 8; ++k)
            print[k * 3] = 1.0f;
        for (int b = 0; b < kBlocks; ++b) {
            for (std::size_t i = 0; i < left.size(); ++i) {
                const std::size_t at = (static_cast<std::size_t>(b * kBlock) + i) * 2;
                left[i] = audio[at];
                right[i] = audio[at + 1];
            }
            engine->process(preset.params, {kBpm, kBpm / 60.0 * b * kBlock / kRate, true}, left.data(), right.data(),
                            kBlock);
            for (std::size_t k = 0; k < 8; ++k) {
                const float v = engine->telemetry().played[static_cast<std::size_t>(knobParam(static_cast<int>(k)))];
                print[k * 3] = std::min(print[k * 3], v);
                print[k * 3 + 1] += v / static_cast<float>(kBlocks);
                print[k * 3 + 2] = std::max(print[k * 3 + 2], v);
            }
        }
        return print;
    };
    return true;
}

} // namespace st::ui
