// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence "Spectral Bench" design tokens: monochrome chrome, one accent, and a spectral palette
// reserved for the signal itself.
#pragma once

#include "vl/ui/model.h"

#include <hba/ui/theme.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vl::ui {

using hba::ui::Live;
using hba::ui::Weight;

// What the lower deck is showing. The bench selects it; the deck follows.
enum class Focus { source, filter1, saturate, filter2, space, output, motion, library };
enum class MotionTab { ampEnv, filtEnv, lfo1, lfo2, matrix };

class StageSpectra;

struct Context {
    explicit Context(Model& m) : model(m) {}

    Model& model;
    // The bench's measured light at every stage, for deck pages that show the same signal. Null
    // until the bench exists.
    const StageSpectra* spectra = nullptr;
    float scale = 1.0f;
    float dt = 1.0f / 60.0f; // seconds since the previous UI tick, clamped
    double now = 0.0;        // seconds since the editor opened
    std::vector<Live*> live;

    // Modulation. What the pointer is over (so a source can show its targets and a control its
    // sources), the source whose depth Alt-drag sets, and a source being carried to a control.
    struct ModTarget {
        visage::Frame* frame = nullptr;
        ParamId id{};
        std::function<bool(float, float)> contains; // frame-local pixels; empty means the whole frame
    };
    std::vector<ModTarget> modTargets;

    // A control still gliding after a flick holds its parameter's gesture open. Anything else
    // about to take hold of that parameter asks it to let go first, so gestures never nest.
    struct Settler {
        virtual ~Settler() = default;
        virtual void settle(ParamId id) = 0;
    };
    std::vector<Settler*> settlers;
    void settle(ParamId id) {
        for (Settler* s : settlers)
            s->settle(id);
    }

    ModSource hoverSource = ModSource::off;
    int hoverParam = -1; // a ParamId, or -1
    ModSource selectedSource = ModSource::lfo1;
    ModSource dragSource = ModSource::off;
    visage::Point dragFrom{}, dragAt{}; // window pixels
    int dropTarget = -1;                // index into modTargets while a carried source is over one

    // Type a value or a name over a control: shows one shared text field at `anchor`'s local bounds.
    // Set by the editor; empty in a context without one.
    std::function<void(visage::Frame& anchor, float x, float y, float w, float h, const std::string& text,
                       float designSize, std::function<void(const std::string&)> commit)>
        editText;

    Focus focus = Focus::filter1;
    Focus beforeLibrary = Focus::filter1;
    MotionTab motionTab = MotionTab::lfo1;
    int sourceTab = 0; // 0 = Osc 1, 1 = Osc 2, 2 = Sub and noise
    std::function<void()> onFocusChanged;

    float px(float designPixels) const { return designPixels * scale; }

    void setFocus(Focus f) {
        if (f == focus)
            return;
        focus = f;
        if (onFocusChanged)
            onFocusChanged();
    }

    // The preset library takes over the deck; asking again returns to what was there.
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }

    void setMotion(MotionTab tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
};

namespace colour {
using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;

inline constexpr unsigned bg = 0xff09090bu;     // deck and chrome
inline constexpr unsigned bgDeep = 0xff040405u; // bench edges
inline constexpr unsigned bgLift = 0xff101013u; // bench centre
inline constexpr unsigned ink = 0xfff3f1ecu;    // all type and line work
inline constexpr unsigned accent = 0xffff5a2au; // index lines, playheads, the selected thing
inline constexpr unsigned alert = 0xffff453au;  // limiter / clip only
inline constexpr unsigned glassDark = 0xff000000u;

inline unsigned inkA(float alpha) { return withAlpha(ink, alpha); }
inline unsigned accentA(float alpha) { return withAlpha(accent, alpha); }
} // namespace colour

// The spectral palette: 0 = lowest audible, 1 = highest. Only the signal is ever drawn with it.
inline unsigned spectralArgb(float t) {
    struct Stop {
        float t;
        unsigned c;
    };
    static constexpr Stop kStops[] = {{0.0f, 0xffff2d2du},  {0.2f, 0xffff7a1au}, {0.38f, 0xffffd21au},
                                      {0.55f, 0xff3ddc6au}, {0.7f, 0xff25c6ffu}, {0.85f, 0xff3a6bffu},
                                      {1.0f, 0xffa64bffu}};
    const float u = std::clamp(t, 0.0f, 1.0f);
    for (std::size_t i = 1; i < std::size(kStops); ++i) {
        if (u <= kStops[i].t)
            return hba::ui::colour::lerpArgb(kStops[i - 1].c, kStops[i].c,
                                             (u - kStops[i - 1].t) / (kStops[i].t - kStops[i - 1].t));
    }
    return kStops[std::size(kStops) - 1].c;
}

// Frequency <-> position on the spectral axis (40 Hz .. 20 kHz, logarithmic).
inline constexpr float kSpecLowHz = 40.0f;
inline constexpr float kSpecHighHz = 20000.0f;
inline float hzToSpec(float hz) {
    return std::clamp(std::log(std::max(hz, 1.0f) / kSpecLowHz) / std::log(kSpecHighHz / kSpecLowHz), 0.0f, 1.0f);
}
inline float specToHz(float t) { return kSpecLowHz * std::pow(kSpecHighHz / kSpecLowHz, std::clamp(t, 0.0f, 1.0f)); }

inline visage::Font font(const Context& context, float designSize, Weight weight = Weight::regular) {
    return hba::ui::fontPx(context.px(designSize), weight);
}

// Plain text in ink at an opacity. Coordinates are in pixels of the current frame.
inline void text(visage::Canvas& canvas, const Context& context, const std::string& s, float x, float y, float w,
                 float h, float designSize, float alpha = 1.0f, Weight weight = Weight::regular,
                 visage::Font::Justification just = visage::Font::kLeft, unsigned argb = colour::ink) {
    if (alpha <= 0.003f || s.empty())
        return;
    canvas.setColor(colour::withAlpha(argb, alpha));
    canvas.text(s, font(context, designSize, weight), just, x, y, w, h);
}

float textWidth(const Context& context, std::string_view s, float designSize, Weight weight = Weight::regular);

// Text whose digits all take the width of a zero, so a changing number does not shiver. Returns the width.
float tabular(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h,
              float designSize, float alpha = 1.0f, Weight weight = Weight::regular,
              visage::Font::Justification just = visage::Font::kLeft, float w = 0.0f, unsigned argb = colour::ink);
float tabularWidth(const Context& context, std::string_view s, float designSize, Weight weight = Weight::regular);

// "G#7" for a frequency (nearest equal-tempered note).
std::string noteName(float hz);

// Small tracked capitals: the label voice of the interface. Returns the drawn width.
float caps(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h,
           float alpha = 0.5f, float designSize = 9.5f, visage::Font::Justification just = visage::Font::kLeft,
           float w = 0.0f, unsigned argb = colour::ink);
float capsWidth(const Context& context, std::string_view s, float designSize = 9.5f);

// The ping-pong delay's repeats as the engine makes them: the left head reads at T and the right
// at 0.75 T, each fed from the other's output at 0.42. `time` is seconds after the dry sound.
struct Echo {
    float time = 0.0f, gain = 0.0f;
    bool right = false;
};
inline constexpr int kEchoGenerations = 6;
inline std::array<Echo, 2 * kEchoGenerations> delayEchoes(float delaySeconds) {
    const float t = std::clamp(delaySeconds, 0.03f, 1.15f);
    std::array<Echo, 2 * kEchoGenerations> out{};
    float left = t, right = 0.75f * t, gain = 1.0f;
    for (int n = 0; n < kEchoGenerations; ++n) {
        out[static_cast<std::size_t>(2 * n)] = {left, gain, false};
        out[static_cast<std::size_t>(2 * n + 1)] = {right, gain, true};
        const float nextLeft = right + t, nextRight = left + 0.75f * t;
        left = nextLeft;
        right = nextRight;
        gain *= 0.42f;
    }
    return out;
}

inline void hline(visage::Canvas& canvas, float x, float y, float w, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.rectangle(x, y - thickness * 0.5f, w, thickness);
}

inline void vline(visage::Canvas& canvas, float x, float y, float h, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.rectangle(x - thickness * 0.5f, y, thickness, h);
}

} // namespace vl::ui
