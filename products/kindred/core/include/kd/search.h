// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "layout.h"
#include "model.h"

namespace kd {
enum class Metric { overall, peers };

Neighbors neighbors(std::span<const Analysis> items, Metric metric, const Cancel& cancel);
std::vector<Scores> classify(std::span<const Analysis> items, const Cancel& cancel);
} // namespace kd
