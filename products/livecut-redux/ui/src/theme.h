// SPDX-License-Identifier: GPL-3.0-or-later
// Livecut Redux on the studio kit: ink on near-black, and its own light, the site's OKLCH hue 43 (the orange of the
// original Livecut's controls). A cut's repeats are told apart by how much light they carry, not by more colours.
#pragma once

#include "lc/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>
#include <hba/ui/theme.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

namespace lc::ui {

class Forecaster; // phrase.h: the editor's forecasts, cached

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

inline constexpr float kHue = 43.0f;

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
    float asFloat() const { return static_cast<float>(h_ % 1000003ull); }

  private:
    std::uint64_t h_ = 1469598103934665603ull;
};

// What the deck shows: one of the eight stations, Motion, or the library.
enum class Focus { phrase, cut, shape, glitch, impact, texture, resonance, output, motion, library };
inline constexpr int kStationCount = 8;
// Motion tabs: the two modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::cut;
    Focus beforeLibrary = Focus::cut;
    int motionTab = 0;
    int cutTab = -1; // the procedure the Cut page shows; -1: the one that plays
    int impactTab = 0;
    int textureTab = 0;
    int resonanceTab = 0;
    // The forecasts this editor draws (phrase.h forecaster()), made on first use and gone with the editor.
    mutable std::shared_ptr<Forecaster> forecast;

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

// ---- Reading values the way the engine reads them --------------------------------------------

inline int choiceOf(const Context& ctx, ParamId id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
inline bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }
inline Procedure procedureOf(const Context& ctx) { return static_cast<Procedure>(choiceOf(ctx, ParamId::procedure)); }
// The procedure the Cut page shows.
inline Procedure shownProcedure(const Context& ctx) {
    return ctx.cutTab >= 0 ? static_cast<Procedure>(ctx.cutTab) : procedureOf(ctx);
}

// A colour of the product's light at a given strength (0..1), mixed toward the ink as it fades: a cut's repeats.
inline unsigned light(const Context& ctx, float alpha) { return ctx.theme.accentA(std::clamp(alpha, 0.0f, 1.0f)); }

} // namespace lc::ui
