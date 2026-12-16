// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Design.h"

namespace kd::ui {
void symbol(Canvas& g, Shape icon, Rect r, Colour c) {
    juce::Graphics::ScopedSaveState saved(g);
    const float scale = std::min(r.getWidth(), r.getHeight()) / 24.f;
    g.addTransform(
        juce::AffineTransform::scale(scale).translated(r.getCentreX() - 12 * scale, r.getCentreY() - 12 * scale));
    g.setColour(c);
    juce::Path p;
    auto move = [&](float x, float y) { p.startNewSubPath(x, y); };
    auto to = [&](float x, float y) { p.lineTo(x, y); };
    auto dot = [&](float x, float y, float radius = 1.6f) {
        g.fillEllipse(x - radius, y - radius, radius * 2, radius * 2);
    };
    switch (icon) {
    case Shape::pin:
        move(8, 3);
        to(16, 3);
        to(15.6f, 9);
        to(18.3f, 13);
        to(18.3f, 14.6f);
        to(5.7f, 14.6f);
        to(5.7f, 13);
        to(8.4f, 9);
        p.closeSubPath();
        move(12, 15);
        to(12, 21);
        break;
    case Shape::folder:
        move(2.5f, 7);
        to(2.5f, 5.7f);
        p.quadraticTo(2.5f, 4, 4.4f, 4);
        to(9, 4);
        to(11.6f, 6.8f);
        to(19.9f, 6.8f);
        p.quadraticTo(21.5f, 6.8f, 21.5f, 8.7f);
        to(21.5f, 17.7f);
        p.quadraticTo(21.5f, 20, 19.3f, 20);
        to(4.7f, 20);
        p.quadraticTo(2.5f, 20, 2.5f, 17.7f);
        p.closeSubPath();
        move(3, 9.5f);
        to(21, 9.5f);
        break;
    case Shape::help:
        p.addEllipse(2, 2, 20, 20);
        move(9.6f, 9.2f);
        p.cubicTo(9.7f, 5.8f, 15, 6, 14.8f, 9.2f);
        p.cubicTo(14.6f, 11.6f, 12, 11, 12, 13.6f);
        dot(12, 17, 1);
        break;
    case Shape::fit:
        for (float x : {-1.f, 1.f})
            for (float y : {-1.f, 1.f}) {
                move(12 + x * 4, 12 + y * 9);
                to(12 + x * 9, 12 + y * 9);
                to(12 + x * 9, 12 + y * 4);
            }
        break;
    case Shape::plus:
        move(12, 4.8f);
        to(12, 19.2f);
        [[fallthrough]];
    case Shape::minus:
        move(4.8f, 12);
        to(19.2f, 12);
        break;
    case Shape::close:
        move(6, 6);
        to(18, 18);
        move(6, 18);
        to(18, 6);
        break;
    case Shape::forward:
    case Shape::back: {
        const float d = icon == Shape::forward ? 1.f : -1.f;
        move(12 - 3 * d, 5);
        to(12 + 4 * d, 12);
        to(12 - 3 * d, 19);
        break;
    }
    case Shape::search:
        p.addEllipse(3, 3, 14, 14);
        move(15.4f, 15.4f);
        to(21, 21);
        break;
    case Shape::nearby:
        p.addEllipse(4, 4, 16, 16);
        dot(12, 12, 2.5f);
        dot(6.35f, 6.35f, 2.3f);
        dot(19, 16, 2.3f);
        break;
    case Shape::map:
        dot(4, 9);
        dot(10, 15, 2.4f);
        dot(13, 5, 2.4f);
        dot(18, 11);
        dot(20, 19);
        dot(4, 20);
        break;
    case Shape::pads:
    case Shape::kit:
        for (int i = 0; i < 4; ++i) {
            auto tile =
                Rect{3.f + static_cast<float>(i % 2) * 10.5f, 3.f + static_cast<float>(i / 2) * 10.5f, 7.5f, 7.5f};
            if (icon == Shape::kit || i == 0)
                g.fillRoundedRectangle(tile, 1.75f);
            else
                p.addRoundedRectangle(tile, 1.75f);
        }
        break;
    case Shape::sample:
        for (int i = 0; i < 7; ++i) {
            constexpr std::array extent{2.f, 5.f, 10.f, 6.f, 3.f, 7.f, 3.f};
            const auto x = 3.f + 3 * static_cast<float>(i), h = extent[static_cast<Id>(i)];
            move(x, 12 - h);
            to(x, 12 + h);
        }
        break;
    case Shape::envelope:
        move(2, 19);
        to(7, 5);
        to(13, 13);
        to(18, 13);
        to(22, 19);
        dot(7, 5, 2.35f);
        dot(13, 13, 2);
        dot(18, 13, 2);
        break;
    case Shape::shuffle:
        move(2, 6);
        to(5, 6);
        p.cubicTo(11, 6, 13, 18, 18, 18);
        to(22, 18);
        move(19, 15);
        to(22, 18);
        to(19, 21);
        move(2, 18);
        to(5, 18);
        p.quadraticTo(7, 18, 9.5f, 15);
        move(14.5f, 9);
        p.quadraticTo(16.5f, 6, 18, 6);
        to(22, 6);
        move(19, 3);
        to(22, 6);
        to(19, 9);
        break;
    case Shape::redo:
    case Shape::undo:
        move(8, 5);
        to(3, 10);
        to(8, 15);
        move(3, 10);
        to(15, 10);
        p.quadraticTo(21, 10, 21, 16);
        to(21, 19);
        if (icon == Shape::redo)
            p.applyTransform(juce::AffineTransform::scale(-1, 1).translated(24, 0));
        break;
    case Shape::sound:
    case Shape::mute:
        move(3, 9);
        to(7, 9);
        to(11.8f, 4.8f);
        to(11.8f, 19.2f);
        to(7, 15);
        to(3, 15);
        p.closeSubPath();
        if (icon == Shape::sound) {
            move(15.4f, 8.3f);
            p.quadraticTo(19, 12, 15.4f, 15.7f);
            move(18.4f, 5.8f);
            p.quadraticTo(24, 12, 18.4f, 18.2f);
        } else {
            move(16.5f, 9.4f);
            to(22, 14.9f);
            move(16.5f, 14.9f);
            to(22, 9.4f);
        }
        break;
    case Shape::more:
        for (float x : {5.f, 12.f, 19.f})
            dot(x, 12);
        break;
    case Shape::loop:
        p.addCentredArc(12, 12, 8.5f, 8.5f, 0, -1.28f, 4.1f, true);
        move(3.5f, 4.5f);
        to(3.5f, 10);
        to(9, 10);
        break;
    case Shape::stop:
        g.fillRoundedRectangle(5.f, 5.f, 14.f, 14.f, 2.f);
        return;
    }
    g.strokePath(p, juce::PathStrokeType(1.65f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace kd::ui
