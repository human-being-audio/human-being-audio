// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "convert.h"
#include <functional>

namespace kd::detail {
bool stretch(std::vector<Frame>& audio, int frames, double rate, const std::function<bool()>& current);
}
