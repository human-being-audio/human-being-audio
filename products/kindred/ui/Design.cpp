// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Design.h"
#include "KindredData.h"
#include <algorithm>
#include <cmath>

namespace kd::ui {
Region region(const Sound& s) {
    using enum Region;
    static constexpr std::array groups{kicks,  snares, claps, hats, hats, toms,   percussion, bass,   synths,
                                       synths, synths, piano, harp, wind, guitar, bass,       pitched};
    return groups[s.label()];
}

Colour paintFor(Region family) {
    static constexpr std::array palette{0xffffa063u, 0xffff80a4u, 0xffc19affu, 0xff60ebd2u, 0xff6dbbffu,
                                        0xffb1cbdeu, 0xffef89eeu, 0xff969affu, 0xffc8e9ffu, 0xffffcddeu,
                                        0xffbcda88u, 0xffe9c26au, 0xffb0b7c0u};
    return Colour(palette[static_cast<Id>(family)]);
}
Colour paintFor(const Sound* s) { return s ? paintFor(region(*s)) : muted; }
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
void caption(Canvas& g, const Text& title, Rect r, Colour c, int align) {
    text(g, title.toUpperCase(), r, 13.5f, c, bold, align, .12f);
}
void rule(Canvas& g, float x, float y, float w, Colour c) {
    g.setColour(c);
    g.fillRect(x, y, w, 1.f);
}
void focusRing(Canvas& g, Rect r) {
    g.setColour(iris);
    g.drawRoundedRectangle(r.reduced(1.25f), 8, 1.6f);
}

void playIcon(Canvas& g, Rect r, Colour accent, bool stopping, bool glow) {
    const float size = std::min(r.getWidth(), r.getHeight());
    const auto centre = r.getCentre();
    const auto circle = r.withSizeKeepingCentre(size, size);
    if (glow) {
        g.setGradientFill(
            {accent.withAlpha(.68f), centre, accent.withAlpha(0.f), centre.translated(size * .96f, 0.f), true});
        g.fillEllipse(circle.expanded(size * .48f));
    }
    g.setGradientFill(
        {accent.interpolatedWith(ink, .18f), circle.getTopLeft(), accent, circle.getBottomRight(), false});
    g.fillEllipse(circle);
    g.setColour(black);
    if (stopping) {
        g.fillRoundedRectangle(circle.reduced(size * .32f), size * .035f);
        return;
    }
    juce::Path p;
    p.addTriangle(centre.x - size * .135f, centre.y - size * .214f, centre.x - size * .135f, centre.y + size * .214f,
                  centre.x + size * .22f, centre.y);
    g.fillPath(p.createPathWithRoundedCorners(size * .027f));
}

void wave(Canvas& g, Rect r, const Sound& s, Colour colour, float progress) {
    progress = s.clip.wavePosition(progress);
    const auto& bins = s.clip.wave;
    const int bars = std::clamp(juce::roundToInt(r.getWidth() / 2.3f), 1, static_cast<int>(bins.size()));
    const float step = r.getWidth() / static_cast<float>(bars);
    const auto mid = r.getCentreY();
    const float played = r.getX() + r.getWidth() * progress;
    rule(g, r.getX(), mid - .5f, r.getWidth(), colour.withAlpha(.64f));
    for (int i = 0; i < bars; ++i) {
        auto begin = bins.begin() + i * static_cast<int>(bins.size()) / bars;
        auto end = bins.begin() + (i + 1) * static_cast<int>(bins.size()) / bars;
        const float h = std::max(1.f, r.getHeight() * static_cast<float>(*std::max_element(begin, end)) / 255.f);
        if (h <= 1.f)
            continue;
        const float x = r.getX() + static_cast<float>(i) * step;
        g.setColour(x < played ? ink : colour);
        g.fillRoundedRectangle(x, mid - h * .5f, step * .71f, h, .6f);
    }
    if (progress > 0 && progress < 1) {
        g.setColour(ink);
        g.fillRect(played, r.getY(), 1.3f, r.getHeight());
    }
}

void cap(Canvas& g, Rect r, const Text& s) {
    panel(g, r, 6, raised, line);
    text(g, s, r, 14, ink, medium, Align::centred);
}

juce::Image mark() {
    const auto src = juce::ImageFileFormat::loadFrom(KindredData::orbit_png, KindredData::orbit_pngSize);
    juce::Image img(juce::Image::ARGB, src.getWidth(), src.getHeight(), true);
    for (int y = 0; y < src.getHeight(); ++y)
        for (int x = 0; x < src.getWidth(); ++x)
            img.setPixelAt(x, y, ink.withAlpha(src.getPixelAt(x, y).getBrightness()));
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
        g.beginTransparencyLayer(.42f);
    if (draw)
        draw(g, r, over || down);
    if (down)
        panel(g, r.reduced(2), 6, black.withAlpha(.15f));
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

void Segments::setup(std::initializer_list<Choice> words, std::function<void(int)> action, bool views, int rows) {
    rowCount = rows;
    withIcon = views;
    for (const auto& choice : words) {
        const auto& word = choice.name;
        auto& button = *buttons.emplace_back(std::make_unique<Action>());
        const int index = static_cast<int>(buttons.size() - 1);
        button.setup(
            *this, word.toLowerCase(), word,
            [this, word, index](Canvas& g, Rect r, bool over) {
                const bool on = index == selected;
                const auto c = on ? (withIcon ? iris : ink) : over ? ink : muted;
                if (withIcon) {
                    if (on || over) {
                        wash(g, r.withTrimmedTop(4), iris.withAlpha(0.f), iris.withAlpha(on ? .12f : .055f));
                        if (on)
                            panel(g, {r.getX() + 10, r.getBottom() - 3, r.getWidth() - 20, 3}, 1.5f, iris);
                    }
                } else if (on || over) {
                    auto area = r.reduced(3);
                    if (on) {
                        wash(g, area, Colour(0xff3e415cu), Colour(0xff2d314au), 7);
                        panel(g, area, 7, ink.withAlpha(0.f), iris.withAlpha(.28f));
                    } else
                        panel(g, area, 7, soft);
                }
                const auto pad = withIcon || tools ? 31.f : 0.f;
                if (pad > 0) {
                    auto x = r.getCentreX() - (length(word, 17, on ? bold : medium) + pad) * .5f;
                    constexpr std::array navigation{Shape::map, Shape::nearby, Shape::kit};
                    constexpr std::array pages{Shape::pads, Shape::sample, Shape::envelope};
                    symbol(g, (withIcon ? navigation : pages)[static_cast<Id>(index)],
                           {x, r.getCentreY() - 11.f, 22, 22}, on ? iris : c);
                }
                text(g, word, r.withTrimmedLeft(pad), 17, c, on ? bold : medium, Align::centred);
            },
            [action, index] { action(index); });
        button.setDescription(choice.help);
        button.setTooltip(choice.help);
        button.setClickingTogglesState(false);
        button.setRadioGroupId(1);
    }
    buttons.front()->setToggleState(true, juce::dontSendNotification);
}

void Segments::select(int index) {
    if (selected == index)
        return;
    selected = index;
    buttons[static_cast<Id>(index)]->setToggleState(true, juce::dontSendNotification);
    repaint();
}
void Segments::paint(Canvas& g) {
    const auto r = getLocalBounds().toFloat();
    if (withIcon)
        return;
    const auto columns = static_cast<int>(buttons.size()) / rowCount;
    for (int row = 0; row < rowCount; ++row) {
        const auto area = buttons[static_cast<Id>(row * columns)]->getBounds().toFloat().withWidth(r.getWidth());
        panel(g, area, 10, inset, ink.withAlpha(.055f));
    }
}
void Segments::resized() {
    const auto cols = static_cast<int>(buttons.size()) / rowCount;
    const int height = (getHeight() - 4 * (rowCount - 1)) / rowCount;
    for (int i = 0; i < cols * rowCount; ++i) {
        const int column = i % cols;
        buttons[static_cast<Id>(i)]->setBounds(column * getWidth() / cols, (i / cols) * (height + 4),
                                               (column + 1) * getWidth() / cols - column * getWidth() / cols, height);
    }
}
} // namespace kd::ui
