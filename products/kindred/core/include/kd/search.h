// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "layout.h"
#include "model.h"

namespace kd {
enum class Metric { overall, peers };

Neighbors neighbors(std::span<const Analysis> items, Metric metric, const Cancel& cancel);
std::vector<Scores> classify(std::span<const Analysis> items, const Cancel& cancel);
} // namespace kd
