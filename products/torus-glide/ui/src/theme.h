// SPDX-License-Identifier: AGPL-3.0-or-later
// Torus Glide on the studio kit: ink on near-black, and its own light, the site's OKLCH hue 198 (a cold glass
// cyan). The five Copedent voices read apart by small turns of that hue, the bass in the accent itself.
#pragma once

#include "tg/ui/model.h"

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

namespace tg::ui {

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

inline constexpr float kHue = 198.0f;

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

  private:
    std::uint64_t h_ = 1469598103934665603ull;
};

// The voices, bass first: the accent, then turns of the hue either side at a little less chroma.
inline unsigned voiceColour(int voice) {
    static const std::array<unsigned, kVoiceCount> kVoices{
        hba::kit::oklchArgb(kHue),
        hba::kit::oklchArgb(kHue + 34.0f, 0.74f, 0.13f),
        hba::kit::oklchArgb(kHue - 30.0f, 0.76f, 0.13f),
        hba::kit::oklchArgb(kHue + 66.0f, 0.72f, 0.12f),
        hba::kit::oklchArgb(kHue - 62.0f, 0.78f, 0.12f),
    };
    return kVoices[static_cast<std::size_t>(std::clamp(voice, 0, kVoiceCount - 1))];
}

// What the deck shows: one of the eight stations, a Motion page, or the library.
enum class Focus { play, spiral, chords, sound, sub, shape, space, output, motion, library };
inline constexpr int kStationCount = 8;
// Motion tabs: the four modulators, then the matrix and the responses.
inline constexpr int kMatrixTab = kModCount;
inline constexpr int kResponsesTab = kModCount + 1;

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::mod1);
    }

    Model& model;
    Focus focus = Focus::play;
    Focus beforeLibrary = Focus::play;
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

// ---- Reading values the way the engine reads them --------------------------------------------

inline int choiceOf(const Context& ctx, ParamId id) {
    const auto& p = ctx.model.param(id);
    return std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0,
                      std::max(0, static_cast<int>(p.choices.size()) - 1));
}
inline bool flagOf(const Context& ctx, ParamId id) { return ctx.model.get(id) >= 0.5f; }

// A value's place in its range, 0..1 (pad positions, shares).
inline float shareOf(const hba::kit::Model& model, ParamId id, float value) {
    const auto& p = model.param(id);
    return p.max > p.min ? std::clamp((value - p.min) / (p.max - p.min), 0.0f, 1.0f) : 0.0f;
}
inline float fromShare(const hba::kit::Model& model, ParamId id, float share) {
    const auto& p = model.param(id);
    return p.min + (p.max - p.min) * std::clamp(share, 0.0f, 1.0f);
}

} // namespace tg::ui
