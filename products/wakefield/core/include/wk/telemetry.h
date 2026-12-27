// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "wk/modulation.h"
#include "wk/params.h"
#include "wk/wavefield_math.h"

#include <hba/dsp/lane_math.h>

#include <array>
#include <cstdint>
#include <type_traits>

namespace wk {

struct TelemetrySnapshot {
    float sampleRate = 48000.0f;
    int gridN = 128;
    ComputeBackend backend = ComputeBackend::cpu;
    bool active = false;
    bool frozen = false;
    float gpuBlockUs = 0.0f;
    float machNumber = 0.0f;
    float excX = 0.36f;
    float excY = 0.46f;
    float pickLX = 0.68f;
    float pickLY = 0.35f;
    float pickRX = 0.68f;
    float pickRY = 0.65f;
    float clampPos = 0.92f;
    float clampActive = 0.0f;
    std::uint8_t clampShape = 1u;
    float floquetDepth = 0.0f;
    float floquetPhase = 0.0f;
    float floquetOrder = 12.0f;
    int note = -1;
    bool noteHeld = false;
    float envLevel = 0.0f;
    float inPeakL = 0.0f;
    float inPeakR = 0.0f;
    float outPeakL = 0.0f;
    float outPeakR = 0.0f;
    float gainReductionDb = 0.0f;
    std::array<float, kParamCount> played{};
    std::array<float, kModSourceCount> source{};
    std::array<float, kModSlotCount> route{};
    std::array<float, kModCount> modPhase{};
    std::array<float, kModCount> modValue{};
    std::array<hba::dsp::LaneTime, kModCount> modTime{};
    std::array<double, kModCount> modClock{};
    std::array<std::int8_t, kVisGridSize * kVisGridSize> field{};
};
static_assert(std::is_trivially_copyable_v<TelemetrySnapshot>, "TelemetrySnapshot crosses a TelemetryChannel by copy");

} // namespace wk
