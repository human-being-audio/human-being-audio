// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>

namespace hba::core {

// The row alone is not an identity. An envelope must go dormant when a new sound reuses the row for
// a different source, destination or via. The eight host ids and their full bipolar ranges stay fixed.
using DepthTarget = std::uint64_t;
inline constexpr int kDepthSlots = 8;

template <class Route> constexpr DepthTarget depthTarget(int row, const Route& route) noexcept {
    if (row < 0 || static_cast<int>(route.source) == 0)
        return 0;
    DepthTarget via = 0;
    if constexpr (requires { route.via; })
        via = static_cast<DepthTarget>(route.via);
    return (via << 48) | (static_cast<DepthTarget>(route.source) << 32) | (static_cast<DepthTarget>(route.dest) << 16) |
           static_cast<DepthTarget>(row);
}

class DepthControls {
  public:
    virtual ~DepthControls() = default;
    virtual DepthTarget target(int index) const = 0;
    virtual std::string label(int index) const = 0;
    virtual void assign(int index, DepthTarget key, const std::string& name, float amount) = 0;
    virtual float amount(int index) const = 0;
    virtual void move(int index, float depth) = 0;
    virtual void finish() = 0;

    int find(DepthTarget key) const {
        if (key != 0)
            for (int i = 0; i < kDepthSlots; ++i)
                if (target(i) == key)
                    return i;
        return -1;
    }
};

} // namespace hba::core
