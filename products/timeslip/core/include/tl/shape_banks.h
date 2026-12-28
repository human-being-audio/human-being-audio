// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/dsp/curve.h>

#include <string_view>

namespace tl {

inline constexpr int kShapeBanks = 8;
inline constexpr int kShapesPerBank = 12;
inline constexpr int kShapeCount = kShapeBanks * kShapesPerBank;

std::string_view bankName(bool gate, int bank) noexcept;
std::string_view shapeName(bool gate, int index) noexcept;
hba::dsp::Curve bankShape(bool gate, int index) noexcept;

} // namespace tl
