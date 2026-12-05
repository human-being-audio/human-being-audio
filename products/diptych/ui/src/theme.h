// SPDX-License-Identifier: AGPL-3.0-or-later
// Diptych on the studio kit: ink on near-black, and two lights, one for each filter: its own OKLCH hue 106 (a
// lime) for Filter 1 and for whatever is selected, and the hue across the wheel from it (a violet) for Filter 2.
// What the two make together is drawn in ink.
#pragma once

#include "dp/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace dp::ui {

using hba::kit::caps;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::smoothstep;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 106.0f;
inline constexpr float kSecondHue = 286.0f;

// A filter's light: Filter 1 the product's accent, Filter 2 the violet.
inline unsigned filterColour(int filter) {
    return filter == 0 ? hba::kit::oklchArgb(kHue) : hba::kit::oklchArgb(kSecondHue, 0.74f, 0.16f);
}

// What a picture shows, as one number: any change in what goes in changes it (FNV-1a over each value's bits), so a
// frame redraws when one of them moved and not otherwise.
class Key {
  public:
    Key& operator()(double v) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof bits);
        h_ = (h_ ^ bits) * 1099511628211ull;
        return *this;
    }
    std::uint64_t value() const { return h_; }
    float asFloat() const { return static_cast<float>(h_ % 16777213ull); }

  private:
    std::uint64_t h_ = 1469598103934665603ull;
};

// What the deck shows: a station, a Motion page, or the library.
enum class Focus { filter1, filter2, circuit, follow, output, motion, library };
inline constexpr int kStationCount = 5;
static_assert(static_cast<int>(Focus::motion) == kStationCount, "the stations are the foci before Motion");
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::filter1;
    Focus beforeLibrary = Focus::filter1;
    int motionTab = 0;

    void setFocus(Focus f) { focus = f; }
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }
    void setMotion(int tab) {
        motionTab = tab;
        focus = Focus::motion;
    }
};

inline int choiceOf(const Context& ctx, ParamId id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
inline bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

} // namespace dp::ui
