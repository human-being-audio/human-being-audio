// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/studio_context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace tl::ui {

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

// Electric Phosphor Seafoam-Emerald (canonical Timeslip accent, clear of alert red at 28 deg).
inline constexpr float kHue = 157.0f;
inline constexpr float kLowBandHue = 72.0f;
inline constexpr float kHighBandHue = 222.0f;
inline constexpr float kGateHue = 312.0f;

inline unsigned bandColour(int band) {
    if (band == 0)
        return hba::kit::oklchArgb(kLowBandHue, 0.78f, 0.145f);
    if (band == 2)
        return hba::kit::oklchArgb(kHighBandHue, 0.76f, 0.145f);
    return hba::kit::oklchArgb(kHue, 0.80f, 0.15f);
}

inline unsigned gateColour() { return hba::kit::oklchArgb(kGateHue, 0.76f, 0.145f); }

enum class Focus { time, bands, gate, tone, output, shapes, splice, traces, motion, library };
inline constexpr int kStationCount = 8;
static_assert(static_cast<int>(Focus::motion) == kStationCount);
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::StudioContext<Model, Focus> {
    explicit Context(Model& m)
        : StudioContext(m, kHue, {.home = Focus::shapes, .matrixTab = kMatrixTab, .voicing = Focus::output}) {
        selectedSource = static_cast<int>(ModSource::macro1);
        openSource = [this, open = std::move(openSource)](int source) {
            requested = static_cast<ModSource>(source);
            if (isTrace(requested))
                traceLane = source - static_cast<int>(kTraceFirst);
            open(source);
        };
        isSourceOpen = [this, shown = std::move(isSourceOpen)](int source) {
            if (source == static_cast<int>(ModSource::tapeHit) && gateAxis != 1)
                return false;
            if (source == static_cast<int>(ModSource::brake) && toneAxis != 1)
                return false;
            if (source == static_cast<int>(ModSource::platter) && timeAxis != 0)
                return false;
            if (isTrace(static_cast<ModSource>(source)))
                return focus == Focus::traces && traceLane == source - static_cast<int>(kTraceFirst);
            return shown(source);
        };
        gateAxis = m.get(ParamId::hitLead) > 0.0f ? 1 : 0;
        toneAxis = m.get(ParamId::airReturn) > 0.0f ? 1 : 0;
        timeAxis =
            m.get(ParamId::readMode) == static_cast<float>(ReadMode::formant) || m.get(ParamId::bodyShift) != 0.0f ? 1
                                                                                                                   : 0;
    }

    bool gateLayer = false;
    bool paired = false;
    int shapeBank = 0;
    int traceLane = 0;
    bool tracePads = false;
    void focusChanged() override {
        if (focus != Focus::traces)
            tracePads = false;
    }
    const visage::Frame* pointerTile = nullptr;
    int spliceAxis = 0;
    int toneAxis = 0;
    int timeAxis = 0;
    int gateAxis = 0;
    ModSource requested = ModSource::off;

    int sourcePage(int source) const override;
    std::optional<Focus> sourceStation(int source) const override;
};

} // namespace tl::ui
