// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include <kd/features.h>

namespace kd {
// Aligned, peak-normalized audio. The long and short spectral views must be populated first.
void describeMotion(std::span<const float, 48000> audio, Features& f);
} // namespace kd
