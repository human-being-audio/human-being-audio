// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Rail.h"
#include <algorithm>

namespace kd::ui {
Rail::Rail(Browser& b, Highlight& hi) : browser(b), state(hi) {
    setOpaque(true);
    setTitle("Pinned sound and nearby sounds");
    setFocusContainerType(FocusContainerType::focusContainer);
    play.setup(
        *this, "reference", "Replay pin",
        [this](Canvas& g, Rect r, bool over) {
            const auto* s = browser.sound(browser.selected());
            if (!s)
                return;
            const auto c = paintFor(s);
            const bool active = state.playing == browser.selected();
            playIcon(g, {0, 8, 56, 56}, over ? c.brighter(.18f) : c, false, active && !browser.session().reduceMotion);
            wave(g, r.withTrimmedLeft(79).reduced(2, 4), *s, c, active ? state.progress : -1);
        },
        [this] { browser.playSlot(0); });
    auto arrow = [this](Action& button, const char* key, const char* title, int dir) {
        button.setup(
            *this, key, title,
            [dir](Canvas& g, Rect r, bool over) {
                if (over)
                    panel(g, r.reduced(4), 7, soft);
                symbol(g, dir < 0 ? Shape::back : Shape::forward, r.withSizeKeepingCentre(23, 23), over ? ink : muted);
            },
            [this, dir] { browser.history(dir); });
    };
    arrow(previous, "previous", "Previous pin  ([)", -1);
    arrow(next, "next", "Next pin  (])", 1);
    details.setup(
        *this, "info", "Sound and library details",
        [](Canvas& g, Rect r, bool over) {
            if (over)
                rule(g, 0, r.getBottom() - 1, r.getWidth(), line);
        },
        [this] {
            if (showInfo)
                showInfo();
        });
    focus.setup(
        {{"Overall", "Match the whole sound, including its tone and texture."},
         {"Instrument", "Find the same instrument across different notes and playing strengths."},
         {"Variety", "Favor different takes and avoid repeated versions of the same strike."},
         {"Attack", "Match the first 30 ms of the hit."},
         {"Body", "Match the sound from 30 to 160 ms after the attack begins."},
         {"Tail", "Match the decay from 160 ms to the end of the first second."}},
        [this](int n) { browser.focus(matchOrder[static_cast<Id>(n)]); }, false, 2);
    addAndMakeVisible(focus);
    for (Id i = 0; i < 8; ++i) {
        const auto n = Text(static_cast<int>(i + 1));
        auto hover = [this, i](bool over) {
            if (onHover)
                onHover(over ? browser.group()[i + 1] : none);
        };
        auditions[i].setup(
            *this, "listen" + n, "Listen " + n,
            [this, i](Canvas& g, Rect r, bool over) { drawItem(g, r, i + 1, over); },
            [this, i] { browser.playSlot(static_cast<int>(i + 1)); });
        pins[i].setup(
            *this, "pin" + n, "Pin sound " + n,
            [](Canvas& g, Rect r, bool over) {
                if (over)
                    panel(g, r.reduced(4, 6), 8, line);
                symbol(g, Shape::pin, r.withSizeKeepingCentre(23, 23), over ? ink : muted);
            },
            [this, i] { browser.pin(browser.group()[i + 1]); });
        auditions[i].hover = hover;
        pins[i].hover = hover;
    }
    refresh();
}

void Rail::drawItem(Canvas& g, Rect r, Id slot, bool over) {
    const auto id = browser.group()[slot];
    const auto* sound = browser.sound(id);
    if (!sound)
        return;
    const bool active = id == state.playing;
    const bool hot = id == state.hover || over;
    const auto c = paintFor(sound);
    if (active || hot) {
        panel(g, r.reduced(0, 2), 8, c.withAlpha(active ? .145f : .07f));
        panel(g, {0, 13, 3, 30}, 1.5f, c);
    }
    const Rect ordinal{6, 0, 30, r.getHeight()};
    if (hot || active)
        playIcon(g, ordinal.withSizeKeepingCentre(25, 25), c, false, active && !browser.session().reduceMotion);
    else
        text(g, Text(static_cast<int>(slot)), ordinal, 16, muted, medium, Align::centred);
    wave(g, {47, 9, 103, r.getHeight() - 18}, *sound, c, active ? state.progress : -1);
    const auto title = r.withTrimmedLeft(175).withTrimmedRight(3);
    text(g, sampleLabel(sound->caption(), title.getWidth() - 1.f, 16.5f), title, 16.5f, ink, regular);
}

void Rail::resized() {
    previous.setBounds(321, 13, 44, 44);
    next.setBounds(362, 13, 44, 44);
    details.setBounds(24, 55, 380, 80);
    play.setBounds(24, 147, 380, 72);
    focus.setBounds(24, 304, 380, 84);
    for (int i = 0; i < 8; ++i) {
        auto y = listStart + i * rowHeight;
        const auto index = static_cast<Id>(i);
        auditions[index].setBounds(13, y, 349, rowHeight);
        pins[index].setBounds(365, y, 48, rowHeight);
    }
}

void Rail::refresh() {
    const auto* s = browser.sound(browser.selected());
    play.setVisible(s != nullptr);
    details.setVisible(s != nullptr);
    if (s) {
        details.label(s->details());
        play.label("Replay " + s->caption() +
                   (browser.standalone()        ? "  (Space)"
                    : browser.session().kitMidi ? ""
                                                : "  (MIDI 36)"));
    }
    const bool history = browser.canStep(1) || browser.canStep(-1);
    previous.setVisible(history);
    next.setVisible(history);
    previous.setEnabled(browser.canStep(-1));
    next.setEnabled(browser.canStep(1));
    focus.select(matchIndex(browser.session().match));
    focus.setEnabled(s != nullptr);
    for (Id i = 0; i < 8; ++i) {
        const auto* hit = browser.sound(browser.group()[i + 1]);
        auditions[i].setVisible(hit != nullptr);
        pins[i].setVisible(hit != nullptr);
        if (hit) {
            auditions[i].label("Listen " + Text(static_cast<int>(i + 1)) + middle() + hit->details());
            pins[i].label("Pin " + hit->caption() + middle() + hit->source);
        }
    }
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
}

void Rail::paint(Canvas& g) {
    g.fillAll(rail);
    g.setColour(line);
    g.fillRect(0, 0, 1, getHeight());
    const auto& session = browser.session();
    const auto* s = browser.sound(browser.selected());
    const auto c = session.highContrast ? ink : muted;
    if (s && !session.highContrast)
        wash(g, {1, 0, 425, 244}, rail.interpolatedWith(paintFor(s), .16f), rail);
    const auto accent = s ? paintFor(s) : muted;
    symbol(g, Shape::pin, {23, 24, 22, 22}, accent);
    caption(g, "Pinned sound", {56, 21, 250, 28}, accent);
    text(g, s ? sampleLabel(s->title, 379, 39, medium, -.035f) : "No pin", {24, 52, 380, 52}, 39, ink, medium,
         Align::centredLeft, -.035f);
    if (s) {
        auto role = labelFor(s);
        float rw = length(role, 16, medium) + 6;
        const auto source = s->source + (s->variation.isEmpty() ? Text() : middle() + s->variation);
        text(g, sampleLabel(source, 366 - rw, 17.5f), {24, 105, 367 - rw, 28}, 17.5f, c);
        text(g, role, {404 - rw, 105, rw, 28}, 16, paintFor(s), medium, Align::centredRight);
    } else
        text(g, "Choose a sound on the map", {24, 108, 380, 40}, 17, c);
    if (s) {
        const auto duration = static_cast<double>(s->clip.frames) / s->clip.rate;
        text(g, Text(s->clip.rate / 1000., 1) + " kHz" + middle() + Text(duration, 3) + " s", {25, 217, 379, 23}, 14, c,
             regular, Align::centredRight);
    }
    rule(g, 24, 245, 380);
    text(g, "Nearby sounds", {24, 257, 380, 43}, 23, ink, bold, Align::centredLeft, -.018f);
    if (s) {
        const auto& group = browser.group();
        const auto count = std::count_if(group.begin() + 1, group.end(), [](Id id) { return id != none; });
        text(g, Text(static_cast<int>(count)) + " / 8", {305, 257, 99, 43}, 15, muted, medium, Align::centredRight);
    }
    for (int i = 0; i < 8; ++i)
        if (browser.group()[static_cast<Id>(i + 1)] != none)
            rule(g, 24, static_cast<float>(listStart + (i + 1) * rowHeight) - 1, 380, line.withAlpha(.7f));
    if (browser.group()[1] == none && !browser.ranking()) {
        const Text empty = !s                         ? "Open a sample folder"
                           : !session.query.isEmpty() ? "No matches. Try another search."
                                                      : "Add more samples to compare.";
        text(g, empty, {24, listStart, 380, 34}, 17, c);
    }
    rule(g, 24, 865, 380);
    if (!browser.standalone() && browser.session().kitMidi) {
        text(g, "MIDI plays the kit. Click to preview sounds.", {24, 889, 384, 31}, 16, ink);
        return;
    }
    if (!browser.standalone()) {
        text(g, "MIDI 36   Replay pin", {24, 889, 177, 31}, 16.5f, ink);
        text(g, "37 to 44   Listen nearby", {212, 889, 192, 31}, 16.5f, ink);
        return;
    }
    cap(g, {24, 889, 74, 31}, "Space");
    text(g, "Replay", {113, 889, 94, 31}, 16.5f, ink);
    cap(g, {230, 889, 58, 31}, Text::fromUTF8("1–8"));
    text(g, "Listen", {305, 889, 86, 31}, 16.5f, ink);
}
} // namespace kd::ui
