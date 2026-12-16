// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Card.h"

namespace kd::ui {
Text lengthText(const Sound& s) {
    if (s.clip.rate <= 0)
        return {};
    const auto seconds = static_cast<double>(s.clip.frames) / s.clip.rate;
    return seconds < 1 ? Text(juce::roundToInt(seconds * 1000)) + " ms" : Text(seconds, 2) + " s";
}

Rect cardPlace(XY dot, float clearance, Rect bounds, std::span<const XY> keep) {
    const float w = std::min(cardWidth, bounds.getWidth()), h = std::min(cardHeight, bounds.getHeight());
    const float gap = clearance + 8;
    const std::array<Rect, 4> tries{
        Rect{dot.x + gap, dot.y - h * .5f, w, h}, Rect{dot.x - gap - w, dot.y - h * .5f, w, h},
        Rect{dot.x - w * .5f, dot.y + gap, w, h}, Rect{dot.x - w * .5f, dot.y - gap - h, w, h}};
    const auto keepOff = Rect{dot.x - clearance, dot.y - clearance, 2 * clearance, 2 * clearance};
    auto clear = [&](Rect r) {
        return std::ranges::none_of(keep, [&](XY p) { return r.expanded(clearance).contains(p); });
    };
    for (const bool strict : {true, false})
        for (const auto& r : tries) {
            const auto inside = r.constrainedWithin(bounds);
            if (!inside.intersects(keepOff) && (!strict || clear(inside)))
                return inside;
        }
    // A dot in a corner of a tiny map: the corner farthest from it.
    const XY far{dot.x < bounds.getCentreX() ? bounds.getRight() - w : bounds.getX(),
                 dot.y < bounds.getCentreY() ? bounds.getBottom() - h : bounds.getY()};
    return {far.x, far.y, w, h};
}

void drawCard(Canvas& g, Rect r, const Sound& s) {
    card(g, r);
    const auto c = paintFor(&s);
    auto area = r.reduced(14, 12);
    const float w = area.getWidth();
    text(g, sampleLabel(s.caption(), w, type::body, medium), area.removeFromTop(18), type::body, ink, medium);
    const auto source = s.source + (s.variation.isEmpty() ? Text{} : middle() + s.variation);
    text(g, sampleLabel(source, w, type::small), area.removeFromTop(17), type::small, secondary);
    area.removeFromTop(8);
    wave(g, area.removeFromTop(28).withWidth(std::min(160.f, w)), s, c);
    area.removeFromTop(8);
    auto line = area.removeFromTop(16);
    const auto name = Text(familyNames[static_cast<Id>(family(s))]);
    const float used = caps(g, name, line, c);
    text(g, Text(juce::roundToInt(s.confidence() * 100)) + "%", line.withTrimmedLeft(used + 8), type::small, tertiary);
    text(g, lengthText(s) + middle() + Text(s.clip.rate / 1000., 1) + " kHz", area.removeFromTop(17), type::small,
         tertiary);
}
} // namespace kd::ui
