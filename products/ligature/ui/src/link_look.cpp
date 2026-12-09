// SPDX-License-Identifier: AGPL-3.0-or-later
#include "link_look.h"
#include "theme.h"

#include <embedded/hba_fonts.h>
#include <hba/kit/context.h>

#include <algorithm>
#include <cmath>

namespace lg::ui::look {

namespace colour {

// The Link editor follows the studio's look: one light, Ligature's own (OKLCH 295), for every part.
unsigned role(Role) {
    static const unsigned light = hba::kit::oklchArgb(lg::ui::kHue);
    return light;
}

} // namespace colour

namespace {
const visage::EmbeddedFile& fontFile(Weight weight) {
    return weight == Weight::semibold ? hba::ui::fonts::Inter_SemiBold_ttf
           : weight == Weight::medium ? hba::ui::fonts::Inter_Medium_ttf
                                      : hba::ui::fonts::Inter_Regular_ttf;
}

// Measured at 100 px and scaled: outline fonts advance linearly with size.
constexpr float kMeasureSize = 100.0f;
constexpr float kCapHeight = 0.7275f; // Inter: 1490 / 2048 units per em

const visage::Font& measureFont(Weight weight) {
    static const auto* regular = new visage::Font(kMeasureSize, fontFile(Weight::regular), 1.0f);
    static const auto* medium = new visage::Font(kMeasureSize, fontFile(Weight::medium), 1.0f);
    static const auto* semibold = new visage::Font(kMeasureSize, fontFile(Weight::semibold), 1.0f);
    return weight == Weight::semibold ? *semibold : weight == Weight::medium ? *medium : *regular;
}
} // namespace

float textWidth(std::string_view text, float size, Weight weight) {
    if (text.empty())
        return 0.0f;
    const auto utf32 = visage::String::convertToUtf32(std::string(text));
    return measureFont(weight).stringWidth(utf32) * size / kMeasureSize;
}

std::string ellipsize(std::string_view text, float size, Weight weight, float width) {
    if (textWidth(text, size, weight) <= width)
        return std::string(text);
    auto utf32 = visage::String::convertToUtf32(std::string(text));
    const std::u32string dots = U"…";
    while (!utf32.empty()) {
        utf32.pop_back();
        while (!utf32.empty() && utf32.back() == U' ')
            utf32.pop_back();
        const auto candidate = utf32 + dots;
        if (measureFont(weight).stringWidth(candidate) * size / kMeasureSize <= width)
            return visage::String::convertToUtf8(candidate);
    }
    return {};
}

void Paint::rect(unsigned argb, float x, float y, float w, float h, float radius) const {
    canvas.setColor(argb);
    if (radius > 0.0f)
        canvas.roundedRectangle(px(x), px(y), px(w), px(h), px(radius));
    else
        canvas.rectangle(px(x), px(y), px(w), px(h));
}

void Paint::border(unsigned argb, float x, float y, float w, float h, float radius, float thickness) const {
    canvas.setColor(argb);
    canvas.roundedRectangleBorder(px(x), px(y), px(w), px(h), px(radius), std::max(1.0f, px(thickness)));
}

void Paint::hgrad(unsigned left, unsigned right, float x, float y, float w, float h, float radius) const {
    hgrad(visage::Gradient(left, right), x, y, w, h, radius);
}

void Paint::hgrad(const visage::Gradient& gradient, float x, float y, float w, float h, float radius) const {
    canvas.setColor(visage::Brush::linear(gradient, {px(x), px(y)}, {px(x + w), px(y)}));
    if (radius > 0.0f)
        canvas.roundedRectangle(px(x), px(y), px(w), px(h), px(radius));
    else
        canvas.rectangle(px(x), px(y), px(w), px(h));
}

void Paint::circle(unsigned argb, float cx, float cy, float radius) const {
    canvas.setColor(argb);
    canvas.circle(px(cx - radius), px(cy - radius), px(2.0f * radius));
}

void Paint::ring(unsigned argb, float cx, float cy, float radius, float thickness) const {
    canvas.setColor(argb);
    const float t = std::max(1.0f, px(thickness));
    canvas.ring(px(cx - radius) - 0.5f * t, px(cy - radius) - 0.5f * t, px(2.0f * radius) + t, t);
}

void Paint::line(unsigned argb, float x1, float y1, float x2, float y2, float thickness) const {
    canvas.setColor(argb);
    if (x1 == x2 || y1 == y2) {
        const float t = std::max(1.0f, px(thickness));
        if (x1 == x2)
            canvas.rectangle(px(x1) - 0.5f * t, px(std::min(y1, y2)), t, px(std::abs(y2 - y1)));
        else
            canvas.rectangle(px(std::min(x1, x2)), px(y1) - 0.5f * t, px(std::abs(x2 - x1)), t);
        return;
    }
    canvas.segment(px(x1), px(y1), px(x2), px(y2), std::max(1.0f, px(thickness)), true);
}

void Paint::text(std::string_view str, float size, Weight weight, unsigned argb, float x, float y, float w, float h,
                 visage::Font::Justification justification) const {
    if (str.empty())
        return;
    canvas.setColor(argb);
    canvas.text(std::string(str), hba::ui::fontPx(px(size), weight), justification, px(x), px(y), px(w), px(h));
}

void Paint::textAt(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                   visage::Font::Justification justification, float width) const {
    if (str.empty())
        return;
    const int horizontal = justification & (visage::Font::kLeft | visage::Font::kRight);
    float left = x;
    if (horizontal == 0)
        left = x - 0.5f * width;
    else if (horizontal == visage::Font::kRight)
        left = x - width;
    // Visage centres a line on its cap height: baseline = top + (height + capHeight) / 2. A box that reaches well
    // below the baseline keeps descenders from being clipped.
    const auto j = static_cast<visage::Font::Justification>(horizontal);
    canvas.setColor(argb);
    const float h = 2.0f * size;
    const float top = baseline - 0.5f * (h + kCapHeight * size);
    canvas.text(std::string(str), hba::ui::fontPx(px(size), weight), j, px(left), px(top), px(width), px(h));
}

float Paint::spaced(std::string_view str, float size, Weight weight, unsigned argb, float x, float baseline,
                    float spacingEm) const {
    const auto utf32 = visage::String::convertToUtf32(std::string(str));
    float pen = x;
    for (char32_t c : utf32) {
        const std::u32string one(1, c);
        const std::string glyph = visage::String::convertToUtf8(one);
        textAt(glyph, size, weight, argb, pen, baseline, visage::Font::kLeft, 4.0f * size);
        pen += measureFont(weight).stringWidth(one) * size / kMeasureSize + spacingEm * size;
    }
    return pen - x - (utf32.empty() ? 0.0f : spacingEm * size);
}

void Paint::dragGripIcon(unsigned argb, float cx, float cy, float size) const {
    const float u = size / 12.0f;
    const float r = std::max(0.85f, 1.05f * u);
    const float dx = 2.0f * u;
    const float dy = 3.2f * u;
    for (int row = -1; row <= 1; ++row) {
        circle(argb, cx - dx, cy + static_cast<float>(row) * dy, r);
        circle(argb, cx + dx, cy + static_cast<float>(row) * dy, r);
    }
}

} // namespace lg::ui::look
