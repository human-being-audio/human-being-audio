// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Analytical curves shared across Orbit Tension's stage and deck graphs, computed directly from co/field_law.h
// so every drawn response matches the engine to probe precision.
#pragma once

#include "co/field_law.h"
#include "theme.h"

#include <hba/kit/graph.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace co::ui {

inline constexpr int kCurvePoints = hba::dsp::kPicturePoints;
using CurvePts = std::array<float, kCurvePoints>;

inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -24.0f;
inline constexpr float kCeilingDb = 18.0f;
inline constexpr hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};

float gridHz(int index) noexcept;
float dbUnit(float db) noexcept;
std::string hzText(double hz);
std::vector<hba::kit::GridLine> toneDbLines();

struct Pictures {
    double sr = 48000.0;
    double subShieldHz = 110.0;
    bool subLock = true;
    hba::dsp::FilterModel filterModel = hba::dsp::FilterModel::thru;
    double filterCutoff = 12000.0;
    double filterRes = 0.15;
    double filterShape = 0.5;
    double tiltDb = 0.0;
    double drive = 0.18;

    CurvePts postToneDb{};
    CurvePts subShieldLpDb{};
    CurvePts satTransfer{};
};

class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}

    const Pictures& now();
    const Pictures& rest();
    float key();

  private:
    Pictures compute(const Params& p) const;

    Context& ctx_;
    Pictures now_{};
    Pictures rest_{};
    std::uint64_t nowHash_ = 0;
    std::uint64_t restHash_ = 0;
    bool nowValid_ = false;
    bool restValid_ = false;
};

} // namespace co::ui
