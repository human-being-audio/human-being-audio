// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"
#include "tl/splice.h"

#include <hba/kit/graph.h>

namespace tl::ui {

using hba::kit::Axis;
using hba::kit::Graph;

inline constexpr Axis kFrequency{20.0f, 20000.0f, true};
inline constexpr Axis kCycleAxis{0.0f, 1.0f};
inline constexpr Axis kSpeedAxis{-2.0f, 2.0f};
inline constexpr Axis kGateAxis{0.0f, 1.0f};
inline constexpr Axis kFilterDbAxis{-24.0f, 24.0f};
inline constexpr Axis kCrossDbAxis{-36.0f, 6.0f};
inline constexpr Axis kSpectrumDbAxis{-90.0f, 0.0f};
inline constexpr Axis kTransferAxis{-1.0f, 1.0f};

float pictureKey(Context& ctx);

inline Scan scanPosition(Context& ctx, bool live = true) {
    return padScan(hba::kit::choiceOf(ctx, ParamId::spliceSlot),
                   live ? ctx.model.effective(ParamId::padScan) : ctx.model.get(ParamId::padScan));
}

inline bool blending(const Scan& scan) { return scan.mix > 0.005 && scan.mix < 0.995; }

inline std::string scanLabel(const Scan& scan) {
    if (blending(scan))
        return std::to_string(scan.first + 1) + " + " + std::to_string(scan.second + 1);
    return std::to_string((scan.mix >= 0.995 ? scan.second : scan.first) + 1);
}

struct ScanView {
    const Scan position;
    const SlotData first, second;
    explicit ScanView(Context& ctx, bool live = true)
        : position(scanPosition(ctx, live)), first(ctx.model.slotData(position.first)),
          second(ctx.model.slotData(position.second)) {}

    Splice apply(Splice splice) const& {
        splice.next = &second;
        splice.blend = position.mix;
        return splice;
    }
    Splice apply(Splice) const&& = delete;
};

void spliceGraph(Context& ctx, Graph& graph);
void velocityGraph(Context& ctx, Graph& graph);
void crossoverGraph(Context& ctx, Graph& graph);
void gateGraph(Context& ctx, Graph& graph);
void toneGraph(Context& ctx, Graph& graph);
void outputGraph(Context& ctx, Graph& graph);

} // namespace tl::ui
