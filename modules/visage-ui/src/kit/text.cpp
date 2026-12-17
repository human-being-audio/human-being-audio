// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/text.h>

#include <hba/core/note_name.h>
#include <hba/dsp/pitch.h>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace hba::kit {

namespace {
constexpr float kTracking = 0.14f; // em, for the small-capital label voice

unsigned resolve(const Context& context, unsigned argb) { return argb == kInk ? context.theme.ink : argb; }

std::u32string upper32(std::string_view s) { return visage::String::convertToUtf32(capsText(s)); }

bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// A unit written after a number, or alone where a caption names it ("PEAK, dBFS").
bool keepsCase(std::string_view s, std::size_t start, std::string_view word) {
    static constexpr std::string_view kUnits[] = {"ms", "Hz", "kHz", "dB", "dBFS", "dBTP"};
    // Short enough to be a word: a unit only after a number and a space ("2 s", "+12 st", but "1ST", "90S").
    static constexpr std::string_view kAfterNumber[] = {"s", "st", "ct"};
    if (start > 0 && s[start - 1] == '\'')
        return false; // "SUB'S"
    if (std::find(std::begin(kUnits), std::end(kUnits), word) != std::end(kUnits))
        return true;
    if (std::find(std::begin(kAfterNumber), std::end(kAfterNumber), word) == std::end(kAfterNumber))
        return false;
    return start > 1 && s[start - 1] == ' ' && isDigit(s[start - 2]);
}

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

void text(visage::Canvas& canvas, const Context& context, const std::string& s, float x, float y, float w, float h,
          float designSize, float alpha, Weight weight, visage::Font::Justification just, unsigned argb) {
    if (alpha <= 0.003f || s.empty())
        return;
    canvas.setColor(hba::ui::colour::withAlpha(resolve(context, argb), alpha));
    canvas.text(s, font(context, designSize, weight), just, x, y, w, h);
}

float textWidth(const Context& context, std::string_view s, float designSize, Weight weight) {
    if (s.empty())
        return 0.0f;
    return font(context, designSize, weight).stringWidth(visage::String::convertToUtf32(std::string(s)));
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
    canvas.setColor(hba::ui::colour::withAlpha(resolve(context, argb), alpha));
    eachTabular(f, text32, [&](char32_t ch, float cx, float natural) {
        if (ch != U' ')
            canvas.text(visage::String(std::u32string(1, ch)), f, visage::Font::kLeft, ox + cx, y, natural + 2.0f, h);
    });
    return total;
}

std::string capsText(std::string_view s) {
    std::string out(s);
    for (std::size_t i = 0; i < s.size();) {
        if (!isLetter(s[i])) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < s.size() && isLetter(s[end]))
            ++end;
        if (!keepsCase(s, i, s.substr(i, end - i))) {
            for (std::size_t k = i; k < end; ++k)
                out[k] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[k])));
        }
        i = end;
    }
    return out;
}

namespace {

template <class Measure> std::string fitWith(std::string_view s, float width, Measure measure) {
    if (measure(s) <= width)
        return std::string(s);
    const std::u32string all = visage::String::convertToUtf32(std::string(s));
    const auto utf8 = [](const std::u32string& t) { return visage::String(t).toUtf8(); };
    const auto trimEnd = [](std::u32string t) {
        while (!t.empty() && t.back() == U' ')
            t.pop_back();
        return t;
    };
    // The last word keeps its space ("… A"), unless it is most of the name.
    std::size_t split = all.find_last_of(U' ');
    if (split == std::u32string::npos || split == 0 || all.size() - split > all.size() / 2)
        split = all.size();
    const std::u32string ellipsis = U"\u2026";
    std::u32string tail = all.substr(split);
    for (std::size_t keep = split; keep > 0; --keep) {
        const std::u32string candidate = trimEnd(all.substr(0, keep)) + ellipsis + tail;
        if (measure(utf8(candidate)) <= width)
            return utf8(candidate);
    }
    // Not even the last word fits after the ellipsis: as much of the start as does.
    for (std::size_t keep = all.size(); keep > 0; --keep) {
        const std::u32string candidate = trimEnd(all.substr(0, keep)) + ellipsis;
        if (measure(utf8(candidate)) <= width)
            return utf8(candidate);
    }
    return {};
}

} // namespace

std::string fitText(const Context& context, std::string_view s, float width, float designSize, Weight weight) {
    return fitWith(s, width, [&](std::string_view t) { return textWidth(context, t, designSize, weight); });
}

std::string fitCaps(const Context& context, std::string_view s, float width, float designSize) {
    return fitWith(s, width, [&](std::string_view t) { return capsWidth(context, t, designSize); });
}

std::string noteName(float hz) {
    if (!(hz > 1.0f))
        return {};
    return hba::core::midiNoteName(static_cast<int>(std::lround(hba::dsp::hzToMidi(static_cast<double>(hz)))));
}

float capsWidth(const Context& context, std::string_view s, float designSize) {
    const auto text32 = upper32(s);
    if (text32.empty())
        return 0.0f;
    const visage::Font f = font(context, designSize, Weight::semibold);
    const float track = context.textPx(designSize) * kTracking;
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
    const float track = context.textPx(designSize) * kTracking;
    float total = 0.0f;
    for (char32_t ch : text32)
        total += f.stringWidth(&ch, 1) + track;
    total -= track;

    float cx = x;
    if (just == visage::Font::kRight)
        cx = x + w - total;
    else if (just == visage::Font::kCenter)
        cx = x + (w - total) * 0.5f;

    canvas.setColor(hba::ui::colour::withAlpha(resolve(context, argb), alpha));
    for (char32_t ch : text32) {
        const float cw = f.stringWidth(&ch, 1);
        if (ch != U' ')
            canvas.text(visage::String(std::u32string(1, ch)), f, visage::Font::kLeft, cx, y, cw + track + 2.0f, h);
        cx += cw + track;
    }
    return total;
}

// OKLCH -> sRGB (Björn Ottosson's OKLab), reducing chroma until the colour is inside sRGB.
unsigned oklchArgb(float hueDegrees, float lightness, float chroma) {
    const double h = static_cast<double>(hueDegrees) * 3.14159265358979323846 / 180.0;
    const auto toSrgb = [](double c) {
        return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(std::max(c, 0.0), 1.0 / 2.4) - 0.055;
    };
    const auto convert = [&](double c, double out[3]) {
        const double L = static_cast<double>(lightness), a = c * std::cos(h), b = c * std::sin(h);
        const double l_ = L + 0.3963377774 * a + 0.2158037573 * b;
        const double m_ = L - 0.1055613458 * a - 0.0638541728 * b;
        const double s_ = L - 0.0894841775 * a - 1.2914855480 * b;
        const double l = l_ * l_ * l_, m = m_ * m_ * m_, s = s_ * s_ * s_;
        out[0] = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
        out[1] = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
        out[2] = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
    };
    double rgb[3]{};
    double c = static_cast<double>(chroma);
    for (int i = 0; i < 40; ++i) { // the largest chroma that fits, by bisection-like stepping
        convert(c, rgb);
        if (rgb[0] >= -1.0e-4 && rgb[0] <= 1.0001 && rgb[1] >= -1.0e-4 && rgb[1] <= 1.0001 && rgb[2] >= -1.0e-4 &&
            rgb[2] <= 1.0001)
            break;
        c *= 0.95;
    }
    unsigned argb = 0xff000000u;
    for (int i = 0; i < 3; ++i) {
        const double v = std::clamp(toSrgb(std::clamp(rgb[i], 0.0, 1.0)), 0.0, 1.0);
        argb |= static_cast<unsigned>(std::lround(v * 255.0)) << (16 - 8 * i);
    }
    return argb;
}

} // namespace hba::kit
