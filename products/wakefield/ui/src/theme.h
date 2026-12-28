// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "wk/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace wk::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::Key;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 188.0f;

inline unsigned machColour(float mach) {
    if (mach >= 1.0f)
        return hba::kit::oklchArgb(64.0f, 0.80f, 0.165f);
    return hba::kit::oklchArgb(lerp(188.0f, 152.0f, std::clamp(mach, 0.0f, 1.0f)), 0.78f, 0.145f);
}

inline const char* backendShortName(ComputeBackend backend) noexcept {
    switch (backend) {
    case ComputeBackend::metal:
        return "Metal";
    case ComputeBackend::d3d11:
        return "D3D11";
    case ComputeBackend::vulkan:
        return "Vulkan";
    default:
        return "CPU Ref";
    }
}

enum class Focus { surface, kinetic, clamp, pickups, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount);
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::surface, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::macro1);
    }

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace wk::ui
