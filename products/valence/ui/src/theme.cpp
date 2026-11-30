// SPDX-License-Identifier: AGPL-3.0-or-later
#include "theme.h"

#include <visage/graphics.h>

#include <cctype>
#include <cmath>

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

namespace {
template <typename Fn> float eachTabular(const visage::Font& f, const std::u32string& text32, Fn&& fn) {
    const char32_t zero = U'0';
    const float digit = f.stringWidth(&zero, 1);
    float x = 0.0f;
    for (char32_t ch : text32) {
        const bool isDigit = ch >= U'0' && ch <= U'9';
        const float natural = f.stringWidth(&ch, 1);
        const float advance = isDigit ? digit : natural;
        fn(ch, x + (advance - natural) * 0.5f, natural);
        x += advance;
    }
    return x;
}
} // namespace

float tabularWidth(const Context& context, std::string_view s, float designSize, Weight weight) {
    const auto text32 = visage::String::convertToUtf32(std::string(s));
    return eachTabular(font(context, designSize, weight), text32, [](char32_t, float, float) {});
}

float tabular(visage::Canvas& canvas, const Context& context, std::string_view s, float x, float y, float h,
              float designSize, float alpha, Weight weight, visage::Font::Justification just, float w, unsigned argb) {
    const auto text32 = visage::String::convertToUtf32(std::string(s));
    if (text32.empty() || alpha <= 0.003f)
        return 0.0f;
    const visage::Font f = font(context, designSize, weight);
    const float total = eachTabular(f, text32, [](char32_t, float, float) {});
    float ox = x;
    if (just == visage::Font::kRight)
        ox = x + w - total;
    else if (just == visage::Font::kCenter)
        ox = x + (w - total) * 0.5f;
    canvas.setColor(colour::withAlpha(argb, alpha));
    eachTabular(f, text32, [&](char32_t ch, float cx, float natural) {
        if (ch != U' ')
            canvas.text(visage::String(std::u32string(1, ch)), f, visage::Font::kLeft, ox + cx, y, natural + 2.0f, h);
    });
    return total;
}

std::string noteName(float hz) {
    static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (!(hz > 1.0f))
        return {};
    const int midi = static_cast<int>(std::lround(69.0f + 12.0f * std::log2(hz / 440.0f)));
    return std::string(kNames[((midi % 12) + 12) % 12]) + std::to_string(midi / 12 - 1);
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
