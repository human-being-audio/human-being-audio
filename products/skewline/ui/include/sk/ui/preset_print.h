// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Canonical spectral fingerprint job for Skewline's preset library (shared by FakeModel and PluginModel).
#pragma once

#include "sk/transform_settings.h"
#include "sk/preset.h"

#include <hba/core/test_signals.h>
#include "sk/wet_tone.h"
#include <hba/kit/library.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sk::ui {

inline bool presetPrintJob(const Preset& preset, std::uint64_t& key, std::function<std::array<float, 24>()>& job) {
    key = std::hash<std::string>{}(serialisePreset(preset));
    // Fast 8192-sample preview through GroupDelayTransformer + Tilt so every library row shows its spectral shape.
    job = [preset] {
        constexpr double kRate = 48000.0;
        constexpr int kFrames = 8192;
        const auto audio = hba::core::testSignal(hba::core::TestSource::mix, kFrames, kRate, 174.0);
        std::vector<float> inL(kFrames), inR(kFrames), outL(kFrames), outR(kFrames);
        for (int i = 0; i < kFrames; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            inL[ui] = audio[ui * 2];
            inR[ui] = audio[ui * 2 + 1];
        }
        const auto& p = preset.params;
        const auto s = buildSettings(p, kRate);
        auto tr = std::make_unique<GroupDelayTransformer>();
        tr->prepare(kFrames * 2);
        FieldReport rep{};
        tr->process(inL.data(), inR.data(), outL.data(), outR.data(), kFrames, s, rep);

        const auto tiltCoefs = hba::dsp::TiltCoefs::make(p[ParamId::tilt], kRate);
        WetTone tone;
        const auto split = hba::dsp::butterworth(s.subPivotHz, kRate);
        const double mix = std::clamp(static_cast<double>(p[ParamId::mix]), 0.0, 1.0);
        for (int i = 0; i < kFrames; ++i) {
            const auto ui = static_cast<std::size_t>(i);
            const auto [wl, wr] = tone.process(outL[ui], outR[ui], split, tiltCoefs, p.on(ParamId::subMono));
            outL[ui] = static_cast<float>(mix * wl + (1.0 - mix) * inL[ui]);
            outR[ui] = static_cast<float>(mix * wr + (1.0 - mix) * inR[ui]);
        }
        return hba::kit::measurePrint(outL, outR, kRate, hba::kit::PrintFrom::start);
    };
    return true;
}

} // namespace sk::ui
