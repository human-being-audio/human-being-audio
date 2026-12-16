// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Design.h"
#include "Brand.h"
#include "KindredData.h"
#include <algorithm>
#include <cmath>

namespace kd::ui {
Region region(const Sound& s) { return family(s); }

// One lightness and chroma for every family, OKLCH L 0.80 C 0.13, so no family shouts over another; the melodic
// families sit lower in chroma and Pitched is nearly neutral. Hue keeps each family's identity.
Colour paintFor(Region f) {
    static constexpr std::array palette{
        0xffffa571u, // Kicks, h 50
        0xffff9eaau, // Snares, h 12
        0xffd1a9ffu, // Claps, h 305
        0xff2fd8d0u, // Hats, h 190
        0xff85c4ffu, // Toms, h 248
        0xffa5ce6fu, // Percussion, h 128
        0xfff59cd8u, // Bass, h 340
        0xffaeb8feu, // Synths, h 278
        0xff82cae3u, // Piano, h 222, C 0.08
        0xff89d0aau, // Harp, h 160, C 0.09
        0xffc7c274u, // Winds, h 105, C 0.10
        0xffe3b667u, // Guitar, h 80, C 0.11
        0xffb3bfceu  // Pitched, h 255, C 0.025
    };
    static_assert(palette.size() == kFamilies);
    return Colour(palette[static_cast<Id>(f)]);
}
Colour paintFor(const Sound* s) { return s ? paintFor(region(*s)) : secondary; }
Text labelFor(const Sound* s) { return s ? s->role() + (s->confidence() < .6f ? " ?" : "") : Text{}; }
Text middle() { return " " + Text::charToString(0xb7) + " "; }

juce::Font font(float size, Weight face, float spacing) {
    using namespace KindredData;
    static const std::array faces{juce::Typeface::createSystemTypefaceFor(InterRegular_ttf, InterRegular_ttfSize),
                                  juce::Typeface::createSystemTypefaceFor(InterMedium_ttf, InterMedium_ttfSize),
                                  juce::Typeface::createSystemTypefaceFor(InterSemiBold_ttf, InterSemiBold_ttfSize)};
    return juce::Font(juce::FontOptions(faces[static_cast<Id>(face)]).withPointHeight(size).withKerningFactor(spacing));
}

float length(const Text& s, float size, Weight face) {
    return juce::GlyphArrangement::getStringWidth(font(size, face), s);
}
// The note, velocity or take often comes last. Keep both ends on a narrow line.
// The full unabridged filename stays in search, the tooltip and the accessibility label.
Text sampleLabel(const Text& name, float available, float size, Weight face, float spacing) {
    const auto f = font(size, face, spacing);
    auto fits = [&](const Text& v) { return juce::GlyphArrangement::getStringWidth(f, v) <= available; };
    if (fits(name))
        return name;
    const Text dots = Text::charToString(0x2026);
    auto clipped = [&](int count) {
        const int first = (count * 2 + 2) / 5;
        return name.substring(0, first).trimEnd() + dots + name.substring(name.length() - count + first).trimStart();
    };
    int lo = 0, hi = name.length();
    while (lo + 1 < hi) {
        const int mid = (lo + hi) / 2;
        if (fits(clipped(mid)))
            lo = mid;
        else
            hi = mid;
    }
    return clipped(lo);
}
void text(Canvas& g, const Text& s, Rect rect, float size, Colour c, Weight face, int align, float spacing) {
    g.setColour(c);
    g.setFont(font(size, face, spacing));
    g.drawText(s, rect, align, true);
}

void panel(Canvas& g, Rect r, float radius, Colour fill, Colour edge, float stroke) {
    g.setColour(fill);
    g.fillRoundedRectangle(r, radius);
    if (!edge.isTransparent()) {
        g.setColour(edge);
        g.drawRoundedRectangle(r.reduced(stroke * .5f), radius, stroke);
    }
}
void wash(Canvas& g, Rect r, Colour upper, Colour lower, float radius) {
    g.setGradientFill({upper, r.getTopLeft(), lower, r.getBottomLeft(), false});
    if (radius > 0)
        g.fillRoundedRectangle(r, radius);
    else
        g.fillRect(r);
}
void glow(Canvas& g, XY point, float radius, Colour c) {
    g.setGradientFill({c, point, c.withAlpha(0.f), point.translated(radius, 0), true});
    g.fillEllipse(point.x - radius, point.y - radius, 2 * radius, 2 * radius);
}
float capsWidth(const Text& s, float size) {
    return std::ceil(juce::GlyphArrangement::getStringWidth(font(size, medium, .12f), s.toUpperCase())) + 1;
}
float caps(Canvas& g, const Text& s, Rect r, Colour c, int align, float size) {
    const auto word = s.toUpperCase();
    const auto f = font(size, medium, .12f);
    g.setColour(c);
    g.setFont(f);
    g.drawText(word, r, align, false);
    return juce::GlyphArrangement::getStringWidth(f, word);
}
void caption(Canvas& g, const Text& title, Rect r, Colour c, int align) { caps(g, title, r, c, align); }
float value(Canvas& g, const Text& number, const Text& unit, Rect r, Colour c, float size) {
    const auto big = font(size, medium, -.01f);
    const auto small = font(type::unit, regular);
    const float wn = juce::GlyphArrangement::getStringWidth(big, number);
    const float wu = unit.isEmpty() ? 0.f : juce::GlyphArrangement::getStringWidth(small, unit) + 5.f;
    const float baseline = r.getY() + big.getAscent();
    const float x = r.getX();
    g.setColour(c);
    g.setFont(big);
    g.drawSingleLineText(number, juce::roundToInt(x), juce::roundToInt(baseline));
    if (wu > 0) {
        g.setColour(tertiary);
        g.setFont(small);
        g.drawSingleLineText(unit, juce::roundToInt(x + wn + 5.f), juce::roundToInt(baseline));
    }
    return wn + wu;
}
void rule(Canvas& g, float x, float y, float w, Colour c) {
    g.setColour(c);
    g.fillRect(x, y, w, 1.f);
}
void hairlineAt(Canvas& g, float x, float y, float h, Colour c) {
    g.setColour(c);
    g.fillRect(x, y, 1.f, h);
}
void focusRing(Canvas& g, Rect r) {
    g.setColour(ink.withAlpha(.7f));
    g.drawRoundedRectangle(r.reduced(.5f), 3, 1.f);
}
void textButton(Canvas& g, Rect r, const Text& word, bool over, bool down, std::optional<Shape> icon, bool on,
                float size) {
    if (over || down)
        panel(g, r, 3, down ? pressedWash : hoverWash);
    const auto c = over || down || on ? ink : secondary;
    if (word.isEmpty()) {
        if (icon)
            symbol(g, *icon, r.withSizeKeepingCentre(16, 16), c);
        return;
    }
    const float wordWidth = length(word, size, medium);
    const float iconWidth = icon ? 22.f : 0.f;
    const float x = r.getCentreX() - (wordWidth + iconWidth) * .5f;
    if (icon)
        symbol(g, *icon, {x, r.getCentreY() - 8, 16, 16}, c);
    text(g, word, {x + iconWidth, r.getY(), wordWidth + 2, r.getHeight()}, size, c, medium);
}
void primaryButton(Canvas& g, Rect r, const Text& word, bool over, bool down, float size) {
    panel(g, r, 3, down ? ink.withAlpha(.82f) : over ? ink.withAlpha(.92f) : ink);
    text(g, word, r, size, ground, medium, Align::centred);
}
void fieldWell(Canvas& g, Rect r, bool focused) { panel(g, r, 3, well, focused ? hairlineStrong : hairline); }
void card(Canvas& g, Rect r) { panel(g, r, 4, well, hairlineStrong); }
void ring(Canvas& g, XY c, float radius, Colour colour, float stroke) {
    g.setColour(colour);
    g.drawEllipse(c.x - radius, c.y - radius, radius * 2, radius * 2, stroke);
}

Rect tapeRail(Rect r, bool compact) {
    return compact ? Rect{r.getX(), r.getBottom() - 6, r.getWidth(), 1}
                   : Rect{r.getX(), r.getBottom() - 8, r.getWidth(), 1};
}
void tape(Canvas& g, Rect r, const TapeLook& t) {
    const float alpha = t.enabled ? 1.f : .45f;
    if (!t.compact) {
        caps(g, t.caption, {r.getX(), r.getY(), r.getWidth(), 14}, secondary.withMultipliedAlpha(alpha));
        value(g, t.number, t.unit, {r.getX(), r.getY() + 18, r.getWidth(), 30}, ink.withMultipliedAlpha(alpha));
    } else {
        caps(g, t.caption, {r.getX(), r.getY(), r.getWidth() * .5f, r.getHeight() - 10},
             secondary.withMultipliedAlpha(alpha));
        text(g, t.number + (t.unit.isEmpty() ? Text{} : " " + t.unit),
             {r.getX(), r.getY(), r.getWidth(), r.getHeight() - 10}, type::small,
             (t.over ? ink : secondary).withMultipliedAlpha(alpha), medium, Align::centredRight);
    }
    const auto rail = tapeRail(r, t.compact);
    g.setColour((t.over ? hairlineStrong : hairline).withMultipliedAlpha(alpha));
    g.fillRect(rail);
    const float at = rail.getX() + rail.getWidth() * std::clamp(t.position, 0.f, 1.f);
    const float from = rail.getX() + rail.getWidth() * std::clamp(t.origin, 0.f, 1.f);
    g.setColour(t.light.withMultipliedAlpha(alpha));
    g.fillRect(Rect{std::min(at, from), rail.getY() - .5f, std::abs(at - from), 2});
    g.setColour(ink.withMultipliedAlpha(alpha));
    g.fillRect(Rect{at - .5f, rail.getY() - 4, 1, 9});
}

void Light::aim(Colour target, bool animate) {
    if (target == to)
        return;
    from = current;
    to = target;
    elapsed = animate ? 0 : duration;
    if (!animate)
        current = to;
}
bool Light::step(double seconds) {
    if (elapsed >= duration)
        return false;
    elapsed = std::min(duration, elapsed + seconds);
    const auto t = static_cast<float>(elapsed / duration);
    current = from.interpolatedWith(to, t * t * (3 - 2 * t));
    return elapsed < duration;
}

void playIcon(Canvas& g, Rect r, Colour accent, bool stopping, bool) {
    const float size = std::min(r.getWidth(), r.getHeight());
    const auto centre = r.getCentre();
    const auto circle = r.withSizeKeepingCentre(size, size);
    g.setColour(accent);
    g.drawEllipse(circle.reduced(.75f), 1.5f);
    if (stopping) {
        g.fillRect(circle.withSizeKeepingCentre(size * .3f, size * .3f));
        return;
    }
    juce::Path p;
    p.addTriangle(centre.x - size * .12f, centre.y - size * .19f, centre.x - size * .12f, centre.y + size * .19f,
                  centre.x + size * .2f, centre.y);
    g.fillPath(p.createPathWithRoundedCorners(size * .03f));
}

void wave(Canvas& g, Rect r, const Sound& s, Colour colour, float progress) {
    progress = s.clip.wavePosition(progress);
    const auto& bins = s.clip.wave;
    const int bars = std::clamp(juce::roundToInt(r.getWidth() / 2.f), 1, static_cast<int>(bins.size()));
    const float step = r.getWidth() / static_cast<float>(bars);
    const auto mid = r.getCentreY();
    const float played = r.getX() + r.getWidth() * progress;
    for (int i = 0; i < bars; ++i) {
        auto begin = bins.begin() + i * static_cast<int>(bins.size()) / bars;
        auto end = bins.begin() + (i + 1) * static_cast<int>(bins.size()) / bars;
        const float h = std::max(1.f, r.getHeight() * static_cast<float>(*std::max_element(begin, end)) / 255.f);
        const float x = r.getX() + static_cast<float>(i) * step;
        g.setColour(progress > 0 && x < played ? ink : colour);
        g.fillRect(x, mid - h * .5f, std::max(1.f, step - 1.f), h);
    }
    if (progress > 0 && progress < 1) {
        g.setColour(ink);
        g.fillRect(played, r.getY(), 1.f, r.getHeight());
    }
}

void cap(Canvas& g, Rect r, const Text& s) {
    panel(g, r, 3, well, hairlineStrong);
    text(g, s, r, type::small, ink, medium, Align::centred);
}

juce::Image mark() {
    juce::Image img(juce::Image::ARGB, 160, 160, true);
    Canvas g(img);
    brand::drawMark(g, {0, 0, 160, 160}, ink);
    return img;
}

Action::Action() : Navigable("") {
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}
void Action::setup(juce::Component& parent, const Text& key, const Text& title, Draw art, std::function<void()> fn) {
    setComponentID(key);
    label(title);
    draw = std::move(art);
    onClick = std::move(fn);
    parent.addAndMakeVisible(this);
}
void Action::label(const Text& title) {
    if (getTitle() == title)
        return;
    setTitle(title);
    setName(title);
    setButtonText(title);
    setTooltip(title);
}
void Action::paintButton(Canvas& g, bool over, bool down) {
    const auto r = getLocalBounds().toFloat();
    if (!isEnabled())
        g.beginTransparencyLayer(.4f);
    if (draw)
        draw(g, r, over || down);
    if (!isEnabled())
        g.endTransparencyLayer();
}
void Action::mouseEnter(const juce::MouseEvent& e) {
    Button::mouseEnter(e);
    if (hover)
        hover(true);
}
void Action::mouseExit(const juce::MouseEvent& e) {
    Button::mouseExit(e);
    if (hover)
        hover(false);
}
void Action::mouseDown(const juce::MouseEvent& e) {
    dragged = false;
    if (context && e.mods.isPopupMenu()) {
        context(e);
        return;
    }
    Navigable::mouseDown(e);
}
void Action::mouseDrag(const juce::MouseEvent& e) {
    if (dragOut && !dragged && e.mods.isLeftButtonDown() && e.getDistanceFromDragStart() > 6 &&
        !getLocalBounds().contains(e.getPosition())) {
        dragged = true;
        setState(buttonNormal);
        dragOut(e);
        return;
    }
    Navigable::mouseDrag(e);
}

void Segments::setup(std::initializer_list<Choice> choices, std::function<void(int)> action, bool, int rows) {
    rowCount = rows;
    for (const auto& choice : choices) {
        const auto& word = choice.name;
        words.push_back(word);
        auto& button = *buttons.emplace_back(std::make_unique<Action>());
        const int index = static_cast<int>(buttons.size() - 1);
        button.setup(
            *this, choice.key.isNotEmpty() ? choice.key : word.toLowerCase(), word,
            [this, index](Canvas& g, Rect r, bool over) {
                const bool on = index == chosen;
                const auto c = on ? ink : over ? secondary : tertiary;
                text(g, words[static_cast<Id>(index)], r, size, c, medium, Align::centred);
            },
            [action, index] { action(index); });
        button.setDescription(choice.help);
        button.setTooltip(choice.help);
        button.setClickingTogglesState(false);
        button.setRadioGroupId(1);
    }
    buttons.front()->setToggleState(true, juce::dontSendNotification);
}
void Segments::label(int index, const Text& word) {
    auto& current = words[static_cast<Id>(index)];
    if (current == word)
        return;
    current = word;
    resized();
    repaint();
}
void Segments::setLight(Colour c) {
    if (light == c)
        return;
    light = c;
    repaint();
}
void Segments::setTextSize(float s) {
    size = s;
    resized();
}
float Segments::naturalWidth(float gap) const {
    float w = 0;
    for (const auto& word : words)
        w += length(word, size, medium) + gap;
    return w;
}
Rect Segments::underline(int index) const {
    const auto b = buttons[static_cast<Id>(index)]->getBounds().toFloat();
    const float w = length(words[static_cast<Id>(index)], size, medium);
    return {b.getCentreX() - w * .5f, b.getBottom() - 2, w, 2};
}
void Segments::select(int index) {
    if (chosen == index)
        return;
    slideFrom = slide.isEmpty() ? underline(chosen) : slide;
    chosen = index;
    buttons[static_cast<Id>(index)]->setToggleState(true, juce::dontSendNotification);
    if (motion && isShowing()) {
        slideStart = juce::Time::getMillisecondCounterHiRes();
        startTimerHz(60);
    } else
        slide = underline(chosen);
    repaint();
}
void Segments::timerCallback() {
    const auto t = std::clamp((juce::Time::getMillisecondCounterHiRes() - slideStart) / 140.0, 0.0, 1.0);
    const auto ease = static_cast<float>(1 - (1 - t) * (1 - t) * (1 - t));
    const auto target = underline(chosen);
    slide = {slideFrom.getX() + (target.getX() - slideFrom.getX()) * ease, target.getY(),
             slideFrom.getWidth() + (target.getWidth() - slideFrom.getWidth()) * ease, 2};
    if (t >= 1) {
        stopTimer();
        slide = target;
    }
    repaint();
}
void Segments::paint(Canvas& g) {
    if (buttons.empty())
        return;
    if (!isTimerRunning())
        slide = underline(chosen);
    g.setColour(light);
    g.fillRect(slide);
}
void Segments::resized() {
    if (buttons.empty())
        return;
    const auto cols = static_cast<int>(buttons.size()) / rowCount;
    const int rowHeight = (getHeight() - 4 * (rowCount - 1)) / rowCount;
    for (int row = 0; row < rowCount; ++row) {
        float total = 0;
        for (int c = 0; c < cols; ++c)
            total += length(words[static_cast<Id>(row * cols + c)], size, medium);
        const float gap = cols > 1 ? (static_cast<float>(getWidth()) - total) / static_cast<float>(cols) : 0.f;
        float x = 0;
        for (int c = 0; c < cols; ++c) {
            const auto i = static_cast<Id>(row * cols + c);
            const float w = length(words[i], size, medium) + gap;
            buttons[i]->setBounds(juce::roundToInt(x), row * (rowHeight + 4),
                                  juce::roundToInt(x + w) - juce::roundToInt(x), rowHeight);
            x += w;
        }
    }
    if (!isTimerRunning())
        slide = underline(chosen);
}
} // namespace kd::ui
