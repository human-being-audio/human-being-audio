// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Design.h"

namespace kd::ui {
// Every icon on one 16-unit grid with a 1.5 px stroke at the size it is drawn, round caps and joins.
void symbol(Canvas& g, Shape icon, Rect r, Colour c) {
    juce::Graphics::ScopedSaveState saved(g);
    const float scale = std::min(r.getWidth(), r.getHeight()) / 16.f;
    g.addTransform(
        juce::AffineTransform::scale(scale).translated(r.getCentreX() - 8 * scale, r.getCentreY() - 8 * scale));
    g.setColour(c);
    juce::Path p;
    auto move = [&](float x, float y) { p.startNewSubPath(x, y); };
    auto to = [&](float x, float y) { p.lineTo(x, y); };
    auto dot = [&](float x, float y, float radius = 1.1f) {
        g.fillEllipse(x - radius, y - radius, radius * 2, radius * 2);
    };
    auto star = [&](bool filled) {
        juce::Path s;
        s.addStar({8, 8.4f}, 5, 2.9f, 6.6f, 0);
        if (filled)
            g.fillPath(s);
        p.addPath(s);
    };
    switch (icon) {
    case Shape::pin:
        move(5.5f, 2);
        to(10.5f, 2);
        to(10.2f, 6);
        to(12, 8.6f);
        to(12, 9.8f);
        to(4, 9.8f);
        to(4, 8.6f);
        to(5.8f, 6);
        p.closeSubPath();
        move(8, 10);
        to(8, 14.5f);
        break;
    case Shape::folder:
        move(1.75f, 4.6f);
        to(1.75f, 3.6f);
        p.quadraticTo(1.75f, 2.75f, 2.7f, 2.75f);
        to(6, 2.75f);
        to(7.6f, 4.5f);
        to(13.3f, 4.5f);
        p.quadraticTo(14.25f, 4.5f, 14.25f, 5.5f);
        to(14.25f, 12.3f);
        p.quadraticTo(14.25f, 13.25f, 13.3f, 13.25f);
        to(2.7f, 13.25f);
        p.quadraticTo(1.75f, 13.25f, 1.75f, 12.3f);
        p.closeSubPath();
        break;
    case Shape::help:
        p.addEllipse(1.5f, 1.5f, 13, 13);
        move(6.2f, 6.1f);
        p.cubicTo(6.3f, 3.9f, 9.9f, 4, 9.8f, 6.2f);
        p.cubicTo(9.7f, 7.8f, 8, 7.5f, 8, 9.2f);
        dot(8, 11.6f, .85f);
        break;
    case Shape::fit:
        for (float x : {-1.f, 1.f})
            for (float y : {-1.f, 1.f}) {
                move(8 + x * 2.8f, 8 + y * 6);
                to(8 + x * 6, 8 + y * 6);
                to(8 + x * 6, 8 + y * 2.8f);
            }
        break;
    case Shape::plus:
        move(8, 3);
        to(8, 13);
        [[fallthrough]];
    case Shape::minus:
        move(3, 8);
        to(13, 8);
        break;
    case Shape::close:
        move(4, 4);
        to(12, 12);
        move(4, 12);
        to(12, 4);
        break;
    case Shape::forward:
    case Shape::back: {
        const float d = icon == Shape::forward ? 1.f : -1.f;
        move(8 - 2 * d, 3.5f);
        to(8 + 2.5f * d, 8);
        to(8 - 2 * d, 12.5f);
        break;
    }
    case Shape::chevron:
        move(3.5f, 6);
        to(8, 10.5f);
        to(12.5f, 6);
        break;
    case Shape::search:
        p.addEllipse(2, 2, 9.5f, 9.5f);
        move(10.2f, 10.2f);
        to(14, 14);
        break;
    case Shape::nearby:
        p.addEllipse(2.5f, 4, 9, 9);
        dot(7, 8.5f, 1.8f);
        dot(13, 3, 1.6f);
        dot(13.6f, 13.4f, 1.1f);
        break;
    case Shape::map:
        dot(3, 6);
        dot(7, 10, 1.6f);
        dot(9, 3.5f, 1.6f);
        dot(12.5f, 7.5f);
        dot(13.5f, 13);
        dot(3, 13.5f);
        break;
    case Shape::pads:
    case Shape::kit:
        for (int i = 0; i < 4; ++i) {
            auto tile = Rect{2.f + static_cast<float>(i % 2) * 7, 2.f + static_cast<float>(i / 2) * 7, 5, 5};
            if (icon == Shape::kit || i == 0)
                g.fillRoundedRectangle(tile, 1);
            else
                p.addRoundedRectangle(tile, 1);
        }
        break;
    case Shape::sample:
        for (int i = 0; i < 7; ++i) {
            constexpr std::array extent{1.f, 3.f, 6.f, 4.f, 2.f, 4.5f, 2.f};
            const auto x = 2.f + 2 * static_cast<float>(i), h = extent[static_cast<Id>(i)];
            move(x, 8 - h);
            to(x, 8 + h);
        }
        break;
    case Shape::envelope:
        move(1.5f, 13);
        to(5, 3.5f);
        to(9, 9);
        to(12, 9);
        to(14.5f, 13);
        break;
    case Shape::shuffle:
        move(1.5f, 4);
        to(3.5f, 4);
        p.cubicTo(7.5f, 4, 8.5f, 12, 12, 12);
        to(14.5f, 12);
        move(12.5f, 10);
        to(14.5f, 12);
        to(12.5f, 14);
        move(1.5f, 12);
        to(3.5f, 12);
        p.quadraticTo(5, 12, 6.5f, 10);
        move(9.5f, 6);
        p.quadraticTo(11, 4, 12, 4);
        to(14.5f, 4);
        move(12.5f, 2);
        to(14.5f, 4);
        to(12.5f, 6);
        break;
    case Shape::redo:
    case Shape::undo:
        move(5.5f, 3.5f);
        to(2, 7);
        to(5.5f, 10.5f);
        move(2, 7);
        to(10, 7);
        p.quadraticTo(14, 7, 14, 11);
        to(14, 13);
        if (icon == Shape::redo)
            p.applyTransform(juce::AffineTransform::scale(-1, 1).translated(16, 0));
        break;
    case Shape::sound:
    case Shape::mute:
        move(2, 6);
        to(4.6f, 6);
        to(7.8f, 3.2f);
        to(7.8f, 12.8f);
        to(4.6f, 10);
        to(2, 10);
        p.closeSubPath();
        if (icon == Shape::sound) {
            move(10.3f, 5.6f);
            p.quadraticTo(12.6f, 8, 10.3f, 10.4f);
            move(12.3f, 3.9f);
            p.quadraticTo(16, 8, 12.3f, 12.1f);
        } else {
            move(10.8f, 6.2f);
            to(14.5f, 9.9f);
            move(10.8f, 9.9f);
            to(14.5f, 6.2f);
        }
        break;
    case Shape::more:
        for (float x : {3.5f, 8.f, 12.5f})
            dot(x, 8);
        break;
    case Shape::loop:
        p.addCentredArc(8, 8, 5.6f, 5.6f, 0, -1.28f, 4.1f, true);
        move(2.4f, 3);
        to(2.4f, 6.7f);
        to(6, 6.7f);
        break;
    case Shape::stop:
        g.fillRect(4.f, 4.f, 8.f, 8.f);
        return;
    case Shape::play: {
        juce::Path t;
        t.addTriangle(5, 3.5f, 5, 12.5f, 12.5f, 8);
        g.fillPath(t.createPathWithRoundedCorners(.8f));
        return;
    }
    case Shape::star:
        star(false);
        break;
    case Shape::starred:
        star(true);
        break;
    case Shape::reveal:
        move(9.5f, 2);
        to(14, 2);
        to(14, 6.5f);
        move(14, 2);
        to(7.5f, 8.5f);
        move(12, 9.5f);
        to(12, 13);
        p.quadraticTo(12, 14, 11, 14);
        to(3, 14);
        p.quadraticTo(2, 14, 2, 13);
        to(2, 5);
        p.quadraticTo(2, 4, 3, 4);
        to(6.5f, 4);
        break;
    case Shape::grip:
        for (float x : {6.f, 10.f})
            for (float y : {4.f, 8.f, 12.f})
                dot(x, y, .95f);
        return;
    case Shape::sort:
        move(5, 13);
        to(5, 3);
        move(2.5f, 5.5f);
        to(5, 3);
        to(7.5f, 5.5f);
        move(11, 3);
        to(11, 13);
        move(8.5f, 10.5f);
        to(11, 13);
        to(13.5f, 10.5f);
        break;
    case Shape::filter:
        move(2, 3.5f);
        to(14, 3.5f);
        to(9.5f, 8.5f);
        to(9.5f, 13);
        to(6.5f, 11.5f);
        to(6.5f, 8.5f);
        p.closeSubPath();
        break;
    }
    g.strokePath(p, juce::PathStrokeType(1.5f / scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace kd::ui
