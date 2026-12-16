// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Rail.h"
#include "Card.h"
#include "SoundList.h"
#include "SoundMenu.h"
#include <algorithm>

namespace kd::ui {
namespace {
constexpr float left = 24, inner = 378;
constexpr int pagesY = 240, bodyY = 286, rowsY = 330, row = 56, footY = 916;
Text number(Id n) { return Text(static_cast<juce::int64>(n)); }
} // namespace

Rail::Rail(Browser& b, Highlight& hi) : browser(b), state(hi), list(std::make_unique<SoundList>(b, hi)) {
    setOpaque(true);
    setTitle("Pinned sound, nearby sounds and results");
    setFocusContainerType(FocusContainerType::focusContainer);
    play.setup(
        *this, "reference", "Replay pin",
        [this](Canvas& g, Rect r, bool over) {
            const auto* s = browser.sound(browser.selected());
            if (!s)
                return;
            const auto c = paintFor(s);
            const bool active = state.playing == browser.selected();
            const auto button = Rect{0, r.getCentreY() - 22, 44, 44};
            g.setColour(over || active ? light : light.withAlpha(.8f));
            g.drawEllipse(button.reduced(.75f), 1.5f);
            symbol(g, active ? Shape::stop : Shape::play, button.withSizeKeepingCentre(16, 16), over ? ink : light);
            wave(g, r.withTrimmedLeft(58), *s, c, active ? state.progress : -1);
        },
        [this] { browser.playSlot(0); });
    play.dragOut = [this](const juce::MouseEvent&) { dragSound(browser, browser.selected(), play); };
    play.context = [this](const juce::MouseEvent& e) {
        showSoundMenu(browser, browser.selected(), play, {e.position.x, e.position.y, 1, 1});
    };
    auto arrow = [this](Action& button, const char* key, const char* title, int dir) {
        button.setup(
            *this, key, title,
            [dir](Canvas& g, Rect r, bool over) {
                textButton(g, r, {}, over, false, dir < 0 ? Shape::back : Shape::forward);
            },
            [this, dir] { browser.history(dir); });
    };
    arrow(previous, "previous", "Previous pin  ([)", -1);
    arrow(next, "next", "Next pin  (])", 1);
    details.setup(
        *this, "info", "Sound and library details",
        [](Canvas& g, Rect r, bool over) {
            if (over)
                panel(g, r.expanded(6, 2), 3, hoverWash);
        },
        [this] {
            if (showInfo)
                showInfo();
        });
    details.context = [this](const juce::MouseEvent& e) {
        showSoundMenu(browser, browser.selected(), details, {e.position.x, e.position.y, 1, 1});
    };
    star.setup(
        *this, "star", "Star pin  (F)",
        [this](Canvas& g, Rect r, bool over) {
            const bool on = browser.starred(browser.selected());
            textButton(g, r, {}, over, false, on ? Shape::starred : Shape::star, on);
        },
        [this] {
            const auto pin = browser.selected();
            browser.star(pin, !browser.starred(pin));
        });
    sorter.setup(
        *this, "sort", "Sort results",
        [this](Canvas& g, Rect r, bool over) {
            textButton(g, r, sortNames[static_cast<Id>(browser.sort())], over, false, Shape::sort, false, type::small);
        },
        [this] { showSortMenu(); });
    pages.setup({{"Nearby", "The eight sounds closest to the pin in the chosen match.", "railNearby"},
                 {"Results", "Every sound the search and the families show.", "railResults"},
                 {"Starred", "The starred sounds the search and the families show.", "railStarred"}},
                [this](int n) { page(static_cast<Page>(n)); });
    addAndMakeVisible(pages);
    focus.setup({{"Overall", "Match the whole sound, including its tone and texture."},
                 {"Instrument", "Find the same instrument across different notes and playing strengths."},
                 {"Variety", "Favor different takes and avoid repeated versions of the same strike."},
                 {"Attack", "Match the first 30 ms of the hit."},
                 {"Body", "Match the sound from 30 to 160 ms after the attack begins."},
                 {"Tail", "Match the decay from 160 ms to the end of the first second."}},
                [this](int n) { browser.focus(matchOrder[static_cast<Id>(n)]); });
    focus.setTextSize(type::small);
    addAndMakeVisible(focus);
    for (Id i = 0; i < 8; ++i) {
        const auto n = Text(static_cast<int>(i + 1));
        auto hover = [this, i](bool over) {
            if (onHover)
                onHover(over ? browser.group()[i + 1] : none);
        };
        auditions[i].setup(
            *this, "listen" + n, "Listen " + n,
            [this, i](Canvas& g, Rect r, bool over) { drawItem(g, r, i + 1, over || pins[i].isMouseOver()); },
            [this, i] { browser.playSlot(static_cast<int>(i + 1)); });
        auditions[i].dragOut = [this, i](const juce::MouseEvent&) {
            dragSound(browser, browser.group()[i + 1], auditions[i]);
        };
        auditions[i].context = [this, i](const juce::MouseEvent& e) {
            showSoundMenu(browser, browser.group()[i + 1], auditions[i], {e.position.x, e.position.y, 1, 1});
        };
        pins[i].setup(
            *this, "pin" + n, "Pin sound " + n,
            [this, i](Canvas& g, Rect r, bool over) {
                if (over || auditions[i].isMouseOver())
                    textButton(g, r.reduced(0, 12), {}, over, false, Shape::pin);
            },
            [this, i] { browser.pin(browser.group()[i + 1]); });
        auditions[i].hover = [this, i, hover](bool over) {
            pins[i].repaint();
            hover(over);
        };
        pins[i].hover = [this, i, hover](bool over) {
            auditions[i].repaint();
            hover(over);
        };
    }
    list->onHover = [this](Id id) {
        if (onHover)
            onHover(id);
    };
    addChildComponent(*list);
    page(nearbyPage);
}
Rail::~Rail() = default;

void Rail::setLight(Colour c) {
    if (light == c)
        return;
    light = c;
    pages.setLight(c);
    focus.setLight(c);
    play.repaint();
}

void Rail::page(Page p) {
    shown = p;
    pages.select(static_cast<int>(p));
    const bool nearby = p == nearbyPage;
    focus.setVisible(nearby);
    for (Id i = 0; i < 8; ++i) {
        const bool has = nearby && browser.sound(browser.group()[i + 1]);
        auditions[i].setVisible(has);
        pins[i].setVisible(has);
    }
    sorter.setVisible(!nearby);
    list->showStarred(p == starredPage);
    list->setVisible(!nearby);
    repaint();
}

void Rail::showSortMenu() {
    juce::PopupMenu menu;
    menu.setLookAndFeel(&menuStyle());
    for (Id i = 0; i < sortNames.size(); ++i)
        menu.addItem(static_cast<int>(i + 1), sortNames[i], true, browser.sort() == static_cast<Sort>(i));
    juce::Component::SafePointer<Rail> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&sorter).withStandardItemHeight(26),
                       [safe](int item) {
                           if (safe && item > 0)
                               safe->browser.sort(static_cast<Sort>(item - 1));
                       });
}

void Rail::drawItem(Canvas& g, Rect r, Id slot, bool over) {
    const auto id = browser.group()[slot];
    const auto* sound = browser.sound(id);
    if (!sound)
        return;
    const bool active = id == state.playing;
    const bool hot = id == state.hover || over;
    const auto c = paintFor(sound);
    if (active || hot)
        panel(g, r.reduced(0, 1).withWidth(r.getWidth() + 34), 4, active ? pressedWash : hoverWash);
    text(g, Text(static_cast<int>(slot)), {0, 0, 18, r.getHeight()}, type::small, hot || active ? ink : tertiary,
         medium, Align::centredRight);
    wave(g, {28, 16, 72, r.getHeight() - 32}, *sound, c, active ? state.progress : -1);
    const float d = browser.distance(slot);
    const Text score = d >= 0 ? Text(std::clamp(juce::roundToInt((1 - d) * 100), 0, 100)) + "%" : Text{};
    const float scoreWidth = score.isEmpty() ? 0.f : 40.f;
    const bool starred = browser.starred(id);
    const float right = r.getWidth() - scoreWidth - (starred ? 22 : 0);
    text(g, sampleLabel(sound->caption(), right - 116, type::body), {112, 0, right - 116, r.getHeight()}, type::body,
         hot || active ? ink : secondary);
    if (starred)
        symbol(g, Shape::starred, {right, r.getCentreY() - 6, 12, 12}, secondary);
    if (!score.isEmpty())
        text(g, score, {r.getWidth() - scoreWidth, 0, scoreWidth - 4, r.getHeight()}, type::small, tertiary, regular,
             Align::centredRight);
}

void Rail::resized() {
    previous.setBounds(338, 10, 32, 32);
    next.setBounds(370, 10, 32, 32);
    details.setBounds(24, 42, 378, 62);
    play.setBounds(24, 116, 378, 72);
    star.setBounds(370, 194, 32, 32);
    pages.setBounds(24, pagesY, juce::roundToInt(pages.naturalWidth(28)), 36);
    sorter.setBounds(282, bodyY, 120, 30);
    focus.setBounds(24, bodyY, 378, 30);
    for (int i = 0; i < 8; ++i) {
        const auto y = rowsY + i * row;
        const auto index = static_cast<Id>(i);
        auditions[index].setBounds(24, y, 344, row);
        pins[index].setBounds(370, y, 32, row);
    }
    list->setBounds(16, rowsY - 6, 394, footY - rowsY - 2);
}

void Rail::refresh() {
    const auto* s = browser.sound(browser.selected());
    play.setVisible(s != nullptr);
    details.setVisible(s != nullptr);
    star.setVisible(s != nullptr);
    if (s) {
        details.label(s->details());
        play.label("Replay " + s->caption() +
                   (browser.standalone()        ? "  (Space)"
                    : browser.session().kitMidi ? ""
                                                : "  (MIDI 36)"));
        star.label(browser.starred(browser.selected()) ? "Unstar pin  (F)" : "Star pin  (F)");
    }
    const bool history = browser.canStep(1) || browser.canStep(-1);
    previous.setVisible(history);
    next.setVisible(history);
    previous.setEnabled(browser.canStep(-1));
    next.setEnabled(browser.canStep(1));
    focus.select(matchIndex(browser.session().match));
    focus.setEnabled(s != nullptr);
    const auto& group = browser.group();
    const auto nearbyCount = std::count_if(group.begin() + 1, group.end(), [](Id id) { return id != none; });
    pages.label(0, "Nearby " + number(static_cast<Id>(nearbyCount)));
    pages.label(1, "Results " + number(browser.count()));
    pages.label(2, "Starred " + number(browser.starredShown()));
    pages.setBounds(24, pagesY, juce::roundToInt(pages.naturalWidth(28)), 36);
    for (Id i = 0; i < 8; ++i) {
        const auto* hit = browser.sound(group[i + 1]);
        auditions[i].setVisible(shown == nearbyPage && hit != nullptr);
        pins[i].setVisible(shown == nearbyPage && hit != nullptr);
        if (hit) {
            auditions[i].label("Listen " + Text(static_cast<int>(i + 1)) + middle() + hit->details());
            pins[i].label("Pin " + hit->caption() + middle() + hit->source);
        }
    }
    sorter.label("Sort results: " + Text(sortNames[static_cast<Id>(browser.sort())]));
    sorter.repaint();
    list->refresh();
    repaint();
}

void Rail::refreshPlayback(Id prior) {
    const auto& slots = browser.group();
    for (Id i = 0; i < slots.size(); ++i)
        if (slots[i] != none && (slots[i] == prior || slots[i] == state.playing || slots[i] == state.hover)) {
            if (i)
                auditions[i - 1].repaint();
            else
                play.repaint();
        }
    list->refreshPlayback(prior);
}

void Rail::paint(Canvas& g) {
    g.fillAll(ground);
    hairlineAt(g, 0, 0, static_cast<float>(getHeight()));
    const auto& session = browser.session();
    const auto* s = browser.sound(browser.selected());
    const float used = caps(g, "Pinned", {left, 14, 120, 24});
    if (s)
        caps(g, familyNames[static_cast<Id>(family(*s))], {left + used + 10, 14, 200, 24}, paintFor(s));
    text(g, s ? sampleLabel(s->title, inner, type::title, bold, -.02f) : Text("No pin"), {left, 42, inner, 40},
         type::title, s ? ink : tertiary, bold, Align::centredLeft, -.02f);
    if (s) {
        const auto source = s->source + (s->variation.isEmpty() ? Text() : middle() + s->variation);
        text(g, sampleLabel(source, inner, type::body), {left, 82, inner, 22}, type::body, secondary);
        text(g, lengthText(*s) + middle() + Text(s->clip.rate / 1000., 1) + " kHz", {left, 194, 300, 32}, type::small,
             tertiary);
    } else
        text(g, "Choose a sound on the map", {left, 82, inner, 22}, type::body, secondary);
    rule(g, left, 232, inner);
    rule(g, left, static_cast<float>(pagesY + 36), inner);
    if (shown == nearbyPage) {
        if (browser.group()[1] == none && !browser.ranking()) {
            const Text empty = !s                         ? "Open a sample folder"
                               : !session.query.isEmpty() ? "No matches. Try another search."
                                                          : "Add more samples to compare.";
            text(g, empty, {left, static_cast<float>(rowsY), inner, 34}, type::body, secondary);
        }
    } else {
        const auto n = shown == starredPage ? browser.starredShown() : browser.count();
        text(g, number(n) + (n == 1 ? " sound" : " sounds") + (browser.sorting() ? middle() + "sorting" : Text{}),
             {left, static_cast<float>(bodyY), 240, 30}, type::small, tertiary);
        if (n == 0)
            text(g, shown == starredPage ? "Star sounds with F or the star on the pin." : "No sounds match.",
                 {left, static_cast<float>(rowsY), inner, 34}, type::body, secondary);
    }
    rule(g, left, static_cast<float>(footY), inner);
    const Rect foot{left, static_cast<float>(footY + 10), inner, 28};
    if (!browser.standalone())
        text(g,
             session.kitMidi ? Text("MIDI plays the kit. Click to preview sounds.")
                             : "MIDI 36 replays the pin" + middle() + "37 to 44 play nearby",
             foot, type::small, tertiary);
    else
        text(g, "Space replay" + middle() + Text::fromUTF8("1–8 nearby") + middle() + "F star" + middle() + "M view",
             foot, type::small, tertiary);
}
} // namespace kd::ui
