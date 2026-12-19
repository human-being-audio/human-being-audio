// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Library.h"
#include <type_traits>

namespace kd::disk {
struct Saved {
    Digest path{};
    Clip clip;
    Point point;
    Scores scores{};
    Analysis audio{};
};
struct Record {
    Saved saved;
    Digest sum{};
};
static_assert(std::is_trivially_copyable_v<Record>);
} // namespace kd::disk
