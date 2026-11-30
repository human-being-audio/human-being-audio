// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Human Being Audio Visage design tokens, typography, and drawing primitives.
#pragma once

#include <embedded/hba_fonts.h>
#include <visage/graphics.h>

#include <algorithm>
#include <cmath>
#include <concepts>
#include <span>
#include <string>
#include <vector>

namespace hba::ui {

struct Live {
    virtual ~Live() = default;
    virtual void tick() = 0;
};

// What every frame of a product editor shares: the product's model, the design-to-pixel scale
// (window width / default width) and the frames the editor ticks at 60 fps.
template <typename ModelT> struct StudioContext {
    explicit StudioContext(ModelT& m) : model(m) {}

    ModelT& model;
    float scale = 1.0f;
    std::vector<Live*> live;

    float px(float designPixels) const { return designPixels * scale; }
};

// Any editor context with a design-to-pixel `scale` and `px()`, such as StudioContext.
template <typename T>
concept ScaledContext = requires(const T& context, float designPixels) {
    { context.scale } -> std::convertible_to<float>;
    { context.px(designPixels) } -> std::convertible_to<float>;
};

namespace colour {
inline constexpr unsigned window = 0xff0a0d12;
inline constexpr unsigned panel = 0xff10151c;
inline constexpr unsigned raised = 0xff161d26;
inline constexpr unsigned edge = 0xff1e2732;
inline constexpr unsigned track = 0xff26313e;

inline constexpr unsigned text = 0xffe6ebf0;
inline constexpr unsigned textDim = 0xff8a95a3;
inline constexpr unsigned textFaint = 0xff566170;

constexpr unsigned withAlpha(unsigned argb, float alpha) {
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    return (argb & 0x00ffffffu) | (static_cast<unsigned>(a * 255.0f + 0.5f) << 24);
}

// Per-channel (alpha included) blend from `a` at t = 0 to `b` at t = 1; t is clamped, NaN reads as 0.
inline unsigned lerpArgb(unsigned a, unsigned b, float t) {
    const float u = std::isfinite(t) ? std::clamp(t, 0.0f, 1.0f) : 0.0f;
    const auto mix = [a, b, u](unsigned shift) {
        const auto ca = static_cast<float>((a >> shift) & 0xffu);
        const auto cb = static_cast<float>((b >> shift) & 0xffu);
        return static_cast<unsigned>(std::lround(ca + (cb - ca) * u)) << shift;
    };
    return mix(24) | mix(16) | mix(8) | mix(0);
}

// Scales the RGB channels by `gain` (clamped to 0..255 per channel), keeping alpha.
inline unsigned scaleRgb(unsigned argb, float gain) {
    const float g = std::isfinite(gain) ? std::max(0.0f, gain) : 0.0f;
    const auto scale = [argb, g](unsigned shift) {
        const auto c = static_cast<float>((argb >> shift) & 0xffu);
        return static_cast<unsigned>(std::lround(std::min(255.0f, c * g))) << shift;
    };
    return (argb & 0xff000000u) | scale(16) | scale(8) | scale(0);
}
} // namespace colour

namespace metric {
inline constexpr float margin = 12.0f;
inline constexpr float pad = 12.0f;
inline constexpr float gap = 8.0f;
inline constexpr float radius = 10.0f;
inline constexpr float radiusSmall = 6.0f;
inline constexpr float row = 22.0f;
inline constexpr float hairline = 1.0f;
inline constexpr float stroke = 1.5f;
} // namespace metric

enum class Weight { regular, medium, semibold };

namespace type {
inline constexpr float label = 11.5f;
inline constexpr float title = 12.0f;
inline constexpr float small = 10.0f;
} // namespace type

inline visage::Font fontPx(float pixelSize, Weight weight = Weight::regular) {
    const auto& file = weight == Weight::semibold ? fonts::Inter_SemiBold_ttf
                       : weight == Weight::medium ? fonts::Inter_Medium_ttf
                                                  : fonts::Inter_Regular_ttf;
    return visage::Font(pixelSize, file);
}

inline void drawPanel(visage::Canvas& canvas, float scale, float x, float y, float width, float height,
                      unsigned fill = colour::panel, float designRadius = metric::radius) {
    const float radius = designRadius * scale;
    canvas.setColor(fill);
    canvas.roundedRectangle(x, y, width, height, radius);
    canvas.setColor(colour::edge);
    canvas.roundedRectangleBorder(x, y, width, height, radius, metric::hairline * scale);
}

inline void drawLabel(visage::Canvas& canvas, float scale, const std::string& text, float x, float y, float width,
                      float height, unsigned colourArgb = colour::textDim,
                      visage::Font::Justification justification = visage::Font::kLeft, float designSize = type::label,
                      Weight weight = Weight::medium) {
    canvas.setColor(colourArgb);
    canvas.text(text, fontPx(designSize * scale, weight), justification, x, y, width, height);
}

inline void drawCurve(visage::Canvas& canvas, float scale, std::span<const float> values, float x, float y, float width,
                      float height, unsigned colourArgb, float low = -1.0f, float high = 1.0f, float fillAlpha = 0.0f,
                      float baseline = 0.0f, float designThickness = metric::stroke) {
    if (values.size() < 2 || width <= 0.0f || height <= 0.0f || !(high > low))
        return;

    const auto toY = [&](float value) {
        return height * (1.0f - std::clamp((value - low) / (high - low), 0.0f, 1.0f));
    };
    const float step = width / static_cast<float>(values.size() - 1);

    visage::Path line;
    line.moveTo(0.0f, toY(values[0]));
    for (std::size_t i = 1; i < values.size(); ++i)
        line.lineTo(step * static_cast<float>(i), toY(values[i]));

    if (fillAlpha > 0.0f) {
        visage::Path area = line;
        area.lineTo(width, toY(baseline));
        area.lineTo(0.0f, toY(baseline));
        area.close();
        canvas.setColor(colour::withAlpha(colourArgb, fillAlpha));
        canvas.fill(area, x, y, width, height);
    }

    canvas.setColor(colourArgb);
    canvas.stroke(line, x, y, width, height, designThickness * scale);
}

// Context-scaled forms of the primitives above: sizes are in design pixels, scaled by context.scale.
template <ScaledContext ContextT>
visage::Font font(const ContextT& context, float designSize, Weight weight = Weight::regular) {
    return fontPx(context.px(designSize), weight);
}

template <ScaledContext ContextT>
void drawPanel(visage::Canvas& canvas, const ContextT& context, float x, float y, float width, float height,
               unsigned fill = colour::panel, float designRadius = metric::radius) {
    drawPanel(canvas, context.scale, x, y, width, height, fill, designRadius);
}

template <ScaledContext ContextT>
void drawLabel(visage::Canvas& canvas, const ContextT& context, const std::string& text, float x, float y, float width,
               float height, unsigned colourArgb = colour::textDim,
               visage::Font::Justification justification = visage::Font::kLeft, float designSize = type::label,
               Weight weight = Weight::medium) {
    drawLabel(canvas, context.scale, text, x, y, width, height, colourArgb, justification, designSize, weight);
}

template <ScaledContext ContextT>
void drawCurve(visage::Canvas& canvas, const ContextT& context, std::span<const float> values, float x, float y,
               float width, float height, unsigned colourArgb, float low = -1.0f, float high = 1.0f,
               float fillAlpha = 0.0f, float baseline = 0.0f, float designThickness = metric::stroke) {
    drawCurve(canvas, context.scale, values, x, y, width, height, colourArgb, low, high, fillAlpha, baseline,
              designThickness);
}

inline void drawChip(visage::Canvas& canvas, float scale, const std::string& text, float width, float height,
                     unsigned textArgb) {
    drawPanel(canvas, scale, 0.0f, 0.0f, width, height, colour::raised, metric::radiusSmall);
    drawLabel(canvas, scale, text, 0.0f, 0.0f, width, height, textArgb, visage::Font::kCenter, type::small);
}

} // namespace hba::ui
