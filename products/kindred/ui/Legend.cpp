// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Legend.h"

namespace kd::ui {
namespace {
constexpr float pad = 8, dot = 6, gap = 6;
Text number(Id n) { return Text(static_cast<juce::int64>(n)); }
bool adding() {
    const auto mods = juce::ModifierKeys::currentModifiers;
    return mods.isCommandDown() || mods.isCtrlDown() || mods.isShiftDown();
}
} // namespace

std::uint32_t legendClick(std::uint32_t current, Family f, bool add) {
    const auto bit = familyBit(f);
    current &= kAllFamilies;
    const auto next = add ? current ^ bit : current == bit ? kAllFamilies : bit;
    return next == 0 ? kAllFamilies : next;
}

Legend::Legend(Browser& b) : browser(b) {
    setTitle("Families");
    setFocusContainerType(FocusContainerType::focusContainer);
    for (Id i = 0; i < kFamilies; ++i) {
        const auto f = static_cast<Family>(i);
        chips[i].setup(
            *this, "family" + Text(familyNames[i]), familyNames[i],
            [this, i, f](Canvas& g, Rect r, bool over) {
                const auto mask = browser.families();
                const bool all = mask == kAllFamilies;
                const bool on = (mask & familyBit(f)) != 0;
                if (over)
                    panel(g, r, 3, hoverWash);
                const auto c = paintFor(f);
                g.setColour(on ? c : c.withAlpha(.3f));
                g.fillEllipse(r.getX() + pad, r.getCentreY() - dot / 2, dot, dot);
                const float x = r.getX() + pad + dot + gap;
                const auto word = Text(familyNames[i]).toUpperCase();
                const float w = capsWidth(word);
                caps(g, word, {x, r.getY(), w + 2, r.getHeight()}, !on ? tertiary : over || !all ? ink : secondary);
                if (counts)
                    text(g, number(browser.familyCounts()[i]),
                         {x + w + gap, r.getY(), r.getRight() - x - w - gap, r.getHeight()}, type::small,
                         on ? tertiary : disabled);
                if (on && !all)
                    g.fillRect(Rect{r.getX() + pad, r.getBottom() - 4, r.getWidth() - 2 * pad, 2});
            },
            [this, f] {
                browser.families(legendClick(browser.families(), f, adding()));
                refresh();
            });
    }
    starred.setup(
        *this, "starredFilter", "Starred",
        [this](Canvas& g, Rect r, bool over) {
            const bool on = browser.starredOnly();
            if (over)
                panel(g, r, 3, hoverWash);
            symbol(g, on ? Shape::starred : Shape::star, {r.getX() + pad - 2, r.getCentreY() - 6, 12, 12},
                   on ? ink : secondary);
            const float x = r.getX() + pad + 10 + gap;
            const float w = capsWidth("STARRED");
            caps(g, "Starred", {x, r.getY(), w + 2, r.getHeight()}, on || over ? ink : secondary);
            text(g, number(browser.starredShown()), {x + w + gap, r.getY(), r.getRight() - x - w - gap, r.getHeight()},
                 type::small, tertiary);
            if (on)
                g.fillRect(Rect{r.getX() + pad, r.getBottom() - 4, r.getWidth() - 2 * pad, 2});
        },
        [this] {
            browser.starredOnly(!browser.starredOnly());
            refresh();
        });
}

void Legend::refresh() {
    if (browser.library() != seen) {
        seen = browser.library();
        present = {};
        if (seen)
            for (const auto& s : seen->sounds)
                present[static_cast<Id>(family(s))] = true;
    }
    const auto mask = browser.families();
    for (Id i = 0; i < kFamilies; ++i) {
        const auto n = browser.familyCounts()[i];
        const bool on = (mask & familyBit(static_cast<Family>(i))) != 0;
        chips[i].setVisible(present[i]);
        chips[i].label(Text(familyNames[i]) + ", " + number(n) + (n == 1 ? " sound" : " sounds") +
                       (mask == kAllFamilies ? Text{}
                        : on                 ? ", shown"
                                             : ", hidden") +
                       ". Click to show only this family; Command-click to add or remove it.");
    }
    const auto n = browser.starredShown();
    starred.label("Starred, " + number(n) + (n == 1 ? " sound" : " sounds") +
                  (browser.starredOnly() ? ", showing starred sounds only" : Text{}) +
                  ". Click to show only starred sounds.");
    layout();
    repaint();
}

void Legend::layout() {
    auto chipWidth = [this](Id i, bool withCount) {
        float w = pad + dot + gap + capsWidth(Text(familyNames[i]).toUpperCase()) + pad;
        if (withCount)
            w += gap + length(number(browser.familyCounts()[i]), type::small);
        return std::ceil(w);
    };
    const float starWidth = std::ceil(pad + 10 + gap + capsWidth("STARRED") + gap +
                                      length(number(browser.starredShown()), type::small) + pad + 6);
    const float available = static_cast<float>(getWidth()) - starWidth - 16;
    float total = 0;
    for (Id i = 0; i < kFamilies; ++i)
        if (present[i])
            total += chipWidth(i, true) + 2;
    counts = total <= available - 16;
    float x = 0;
    for (Id i = 0; i < kFamilies; ++i) {
        if (!present[i])
            continue;
        const float w = chipWidth(i, counts) + (counts ? 6 : 0);
        chips[i].setBounds(juce::roundToInt(x), 4, juce::roundToInt(w), getHeight() - 8);
        x += w + 2;
    }
    starred.setBounds(getWidth() - juce::roundToInt(starWidth), 4, juce::roundToInt(starWidth), getHeight() - 8);
}

void Legend::resized() { layout(); }

void Legend::paint(Canvas& g) {
    const auto x = static_cast<float>(starred.getX()) - 8;
    hairlineAt(g, x, 12, static_cast<float>(getHeight()) - 24);
}
} // namespace kd::ui
