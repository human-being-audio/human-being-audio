// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Roll.h"

namespace afterbar {
class BarPicker final : public juce::Component {
    using String = juce::String;
    using Button = juce::TextButton;
    static constexpr int pageSize = 5, left = 186, span = 696;
    struct Bar final : Button {
        Source clip;
        int bar = 0, low = 0, high = 0;
        juce::Colour hue;
        void paintButton(juce::Graphics& g, bool hover, bool down) override {
            const bool chosen = getToggleState();
            auto box = getLocalBounds().toFloat().reduced(2);
            g.setColour(chosen ? hue : down ? line : hover || hasKeyboardFocus(true) ? hue.withAlpha(.21f) : ground);
            g.fillRoundedRectangle(box, 5);
            g.setColour(hasKeyboardFocus(true) ? ink : chosen ? hue : line);
            g.drawRoundedRectangle(box, 5, hasKeyboardFocus(true) ? 2.f : 1.f);
            if (!clip)
                return;
            const auto colour = chosen ? ground : hue;
            const int ticks = clip->grid.ticks();
            box = box.reduced(10, 10);
            for (auto n : clip->notes) {
                int x = n.tick - bar * ticks;
                if (x < 0 || x >= ticks)
                    continue;
                float y = (high - n.pitch) / float(std::max(1, high - low));
                g.setColour(colour.withAlpha(.48f + .52f * n.velocity / 127.f));
                g.fillRoundedRectangle(box.getX() + x * box.getWidth() / ticks, box.getY() + y * (box.getHeight() - 3),
                                       std::max(2.f, std::min(n.length, ticks - x) * box.getWidth() / ticks), 3, 1);
            }
            if (chosen) {
                const float x = float(getWidth()) - 18;
                g.setColour(ground);
                g.drawLine(x - 2, 11, x + 1, 14, 1.7f);
                g.drawLine(x + 1, 14, x + 6, 8, 1.7f);
            }
        }
    };
    Processor& processor;
    Song song;
    std::vector<int> slots, choices;
    Button play, solo, prev, next, all[pageSize];
    Bar cells[pageSize][variationBars];
    int page = 0, low = 127, high = 0, cursor = -1;
    bool running = false, usePrints = false, isolated = false;
    String message;
    Source draft;
    juce::Colour colour(int slot) const { return slot < 2 ? ink : hues[(slot - 2) % maxLanes]; }
    String name(int slot) const {
        return slot < 2 ? "Source " + slotName(slot)
                        : String(slot - 1).paddedLeft('0', 2) + "    " + String(song.lane().takes[slot - 2].name);
    }
    int width() const { return span / int(choices.size()); }
    void stop() {
        if (running)
            processor.preview.stop();
        running = false;
        cursor = -1;
        play.setButtonText("Play loop");
        repaint();
    }
    void audition() {
        try {
            auto path = isolated ? Timeline{{draft, 0, song.focus, song.lane().pick}} : timeline(song, Listen::mix);
            for (auto& seg : path) {
                if (seg.lane == song.focus)
                    seg.clip = draft;
                else if (usePrints && seg.clip->alignedPrint())
                    seg.clip = seg.clip->sound;
            }
            int tick = running ? std::max(0, processor.preview.position.load()) : 0;
            processor.preview.start(path, processor.sampleRate.load(), tick % draft->ticks(), false, draft->ticks());
            running = true;
            play.setButtonText("Stop loop");
        } catch (const std::exception& e) {
            stop();
            message = e.what();
            setDescription(message);
        }
        repaint();
    }
    int rowHeight() const { return 310 / std::clamp(int(slots.size()) - page, 3, pageSize); }
    void drawRows() {
        for (int r = 0; r < pageSize; ++r) {
            int idx = page + r;
            bool visible = idx < int(slots.size());
            auto& head = all[r];
            head.setVisible(visible);
            const int y = 128 + rowHeight() * r;
            if (visible) {
                int slot = slots[idx];
                head.setButtonText(name(slot));
                head.setName("Use all of " + name(slot));
                head.setTooltip("Use all bars from " + name(slot));
                head.setBounds(14, y + 3, 164, rowHeight() - 7);
                head.setColour(Button::textColourOffId, colour(slot));
            }
            for (int b = 0; b < variationBars; b++) {
                auto& c = cells[r][b];
                c.setVisible(visible && b < int(choices.size()));
                if (!c.isVisible()) {
                    c.clip.reset();
                    continue;
                }
                int slot = slots[idx];
                c.clip = song.lane().at(slot);
                c.bar = b;
                c.low = low;
                c.high = high;
                c.hue = colour(slot);
                c.setBounds(left + b * width(), y, width(), rowHeight() - 1);
                c.setName(name(slot) + ", bar " + String(b + 1));
                c.setComponentID("Slot " + String(slot) + " bar " + String(b + 1));
                c.setTooltip("Choose " + c.getName());
                c.setToggleState(choices[b] == slot, juce::dontSendNotification);
                c.repaint();
            }
        }
        prev.setEnabled(page > 0);
        next.setEnabled(page + pageSize < int(slots.size()));
        repaint();
    }
    void update() {
        drawRows();
        draft.reset();
        bool fresh = false;
        try {
            draft = std::make_shared<Clip>(pickBars(song.lane(), choices));
            auto existing = std::find_if(slots.begin(), slots.end(),
                                         [&](int slot) { return song.lane().at(slot)->notes == draft->notes; });
            fresh = existing == slots.end();
            message = fresh ? "New combination ready. The original takes stay in place."
                            : "Matches " + name(*existing) + ". Pick a different bar to make a new take.";
            if (running)
                audition();
        } catch (const std::exception& e) {
            stop();
            message = e.what();
        }
        play.setEnabled(bool(draft));
        String summary;
        for (int i = 0; i < int(choices.size()); ++i)
            summary += "Bar " + String(i + 1) + ", " + name(choices[i]) + ". ";
        setDescription(summary + message);
        canSave(fresh && song.lane().takes.size() < takeLimit);
    }

  public:
    std::function<void(bool)> canSave;
    explicit BarPicker(Processor& p) : processor(p) {
        auto setup = [&](Button& b, String title, int x, int w) {
            b.setName(title);
            b.setComponentID(title);
            b.setButtonText(title);
            b.setBounds(x, 44, w, 38);
            b.setMouseCursor(juce::MouseCursor::PointingHandCursor);
            addAndMakeVisible(b);
        };
        setup(play, "Play loop", 611, 116);
        setup(solo, "Solo", 733, 72);
        setup(prev, "<", 811, 33);
        setup(next, ">", 849, 33);
        prev.setName("Earlier takes");
        next.setName("Later takes");
        play.setColour(Button::textColourOffId, accent);
        solo.setToggleable(true);
        solo.setTooltip("Isolate this part. Turn off to hear the other audible tracks.");
        play.onClick = [this] {
            if (running)
                stop();
            else
                audition();
        };
        solo.onClick = [this] {
            isolated = !isolated;
            solo.setToggleState(isolated, juce::dontSendNotification);
            if (running)
                audition();
        };
        prev.onClick = [this] {
            page = std::max(0, page - pageSize);
            drawRows();
        };
        next.onClick = [this] {
            page += pageSize;
            drawRows();
        };
        for (int r = 0; r < pageSize; ++r) {
            setup(all[r], "Row " + String(r + 1), 0, 0);
            all[r].onClick = [this, r] {
                std::fill(choices.begin(), choices.end(), slots.at(page + r));
                update();
            };
            for (int b = 0; b < variationBars; b++) {
                auto& c = cells[r][b];
                addChildComponent(c);
                c.setToggleable(true);
                c.setMouseCursor(juce::MouseCursor::PointingHandCursor);
                c.onClick = [this, r, b] {
                    choices.at(b) = slots.at(page + r);
                    update();
                };
            }
        }
    }
    void reset() {
        stop();
        for (auto& row : cells)
            for (auto& c : row)
                c.clip.reset();
        song = {};
        draft.reset();
        choices.clear();
        slots.clear();
    }
    void prepare(const Song& s, bool prints) {
        reset();
        song = s;
        usePrints = prints;
        isolated = false;
        solo.setToggleState(false, juce::dontSendNotification);
        auto& l = song.lane();
        choices.assign(l.selected()->bars, l.pick);
        low = 127;
        high = 0;
        page = 0;
        for (int i = 0; i < 2 + int(l.takes.size()); ++i) {
            auto c = l.at(i);
            if (!c || !samePerformance(*c, *l.selected()))
                continue;
            if (i == l.pick)
                page = int(slots.size()) / pageSize * pageSize;
            slots.push_back(i);
            for (auto n : c->notes) {
                low = std::min(low, n.pitch);
                high = std::max(high, n.pitch);
            }
        }
        update();
    }
    Clip result() const { return *draft; }
    void tick() {
        if (!running || !processor.preview.ready())
            return;
        int t = processor.preview.position.load();
        if (t < 0) {
            stop();
            return;
        }
        if (cursor != t) {
            cursor = t;
            repaint();
        }
    }
    void paint(juce::Graphics& g) override {
        if (choices.empty())
            return;
        label(g, "VARY    /    " + String(song.lane().name).toUpperCase() + "    /    LOCAL PREVIEW", {15, 6, 587, 29},
              14, accent, true);
        label(g, "Pick a take for each bar", {14, 37, 587, 51}, 33, ink, true);
        label(g,
              "TAKES   " + String(page + 1) + "-" + String(std::min(int(slots.size()), page + pageSize)) + " / " +
                  String(slots.size()),
              {15, 91, 164, 33}, 13, muted, true);
        label(g, "YOUR TAKE", {15, 447, 159, 30}, 12, muted, true);
        label(g, String(choices.size()) + " bars    /    " + String(song.lane().selected()->grid.bpm, 1) + " BPM",
              {15, 473, 166, 28}, 14, ink);
        for (int b = 0; b < int(choices.size()); ++b) {
            int x = left + b * width();
            auto hue = colour(choices[b]);
            label(g, "BAR " + String(b + 1), {x + 10, 91, width() - 12, 33}, 13, hue, true);
            g.setColour(hue.withAlpha(.12f));
            g.fillRoundedRectangle(float(x + 3), 450.f, float(width() - 6), 52.f, 4);
            g.setColour(hue);
            g.fillRoundedRectangle(float(x + 3), 450.f, float(width() - 6), 4.f, 2);
            auto title = width() >= 140 ? name(choices[b]) : slotName(choices[b]);
            label(g, title, {x + 11, 458, width() - 20, 40}, 15, hue, true);
        }
        label(g, "Choose a row for the whole phrase. Play loop uses a guide sound for this part.", {15, 513, 870, 34},
              16, ink);
        label(g, message, {15, 549, 865, 33}, 15, draft ? muted : hues[0]);
    }
    void paintOverChildren(juce::Graphics& g) override {
        if (cursor < 0 || !draft)
            return;
        float x = left + width() * choices.size() * float(cursor) / draft->ticks();
        g.setColour(ground);
        g.drawLine(x, 119, x, 454, 4);
        g.setColour(ink);
        g.drawLine(x, 119, x, 454, 2);
        g.fillEllipse(x - 4, 115, 8, 8);
    }
};
} // namespace afterbar
