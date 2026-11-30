// SPDX-License-Identifier: AGPL-3.0-or-later
#include "theme.h"

#include <visage/graphics.h>

#include <cctype>

namespace vl::ui {

namespace {
constexpr float kTracking = 0.14f; // em, for the small-capital label voice

std::u32string upper32(std::string_view s) {
    std::u32string out = visage::String::convertToUtf32(std::string(s));
    for (auto& ch : out) {
        if (ch < 128)
            ch = static_cast<char32_t>(std::toupper(static_cast<int>(ch)));
    }
    return out;
}
} // namespace

float textWidth(const Context& context, std::string_view s, float designSize, Weight weight) {
    if (s.empty())
        return 0.0f;
    return font(context, designSize, weight).stringWidth(visage::String::convertToUtf32(std::string(s)));
}

float capsWidth(const Context& context, std::string_view s, float designSize) {
    const auto text32 = upper32(s);
    if (text32.empty())
        return 0.0f;
    const visage::Font f = font(context, designSize, Weight::semibold);
    const float track = context.px(designSize) * kTracking;
    float w = 0.0f;
    for (char32_t ch : text32)
        w += f.stringWidth(&ch, 1) + track;
    return w - track;
}

float caps(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h, float alpha,
           float designSize, visage::Font::Justification just, float w, unsigned argb) {
    const auto text32 = upper32(s);
    if (text32.empty() || alpha <= 0.003f)
        return 0.0f;
    const visage::Font f = font(context, designSize, Weight::semibold);
    const float track = context.px(designSize) * kTracking;
    float total = 0.0f;
    for (char32_t ch : text32)
        total += f.stringWidth(&ch, 1) + track;
    total -= track;

    float cx = x;
    if (just == visage::Font::kRight)
        cx = x + w - total;
    else if (just == visage::Font::kCenter)
        cx = x + (w - total) * 0.5f;

    canvas.setColor(colour::withAlpha(argb, alpha));
    for (char32_t ch : text32) {
        const float cw = f.stringWidth(&ch, 1);
        if (ch != U' ')
            canvas.text(visage::String(std::u32string(1, ch)), f, visage::Font::kLeft, cx, y, cw + track + 2.0f, h);
        cx += cw + track;
    }
    return total;
}

} // namespace vl::ui
