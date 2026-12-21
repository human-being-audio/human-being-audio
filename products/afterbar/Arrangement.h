// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "InstrumentSound.h"
#include "Lineage.h"
#include "Zone.h"

namespace afterbar {
// One clip of the arrangement: a part's source, landing or take, drawn as its notes or its wave.
class Cell final : public ExportButton {
  public:
    Source data;
    juce::Colour hue;
    bool chosen = false, focused = false, audible = true, pairing = false, onLine = false;
    // The request sends this clip, or writes its take here.
    bool sent = false, writes = false;
    juce::String origin;
    // The clip's commands, which a right-click on a filled cell offers.
    std::function<juce::PopupMenu()> menu;
    void mouseDown(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu())
            ExportButton::mouseDown(e);
        else if (menu && data)
            if (auto commands = menu(); commands.getNumItems() > 0) {
                commands.setLookAndFeel(&getLookAndFeel());
                commands.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
            }
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!e.mods.isPopupMenu())
            ExportButton::mouseDrag(e);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        auto area = getLocalBounds().toFloat();
        const bool lit = chosen && data;
        const bool solid = lit && focused;
        auto bg = solid ? hue : lit ? paper.interpolatedWith(hue, .17f) : paper;
        if (!audible && !focused)
            bg = bg.interpolatedWith(ground, .5f);
        const auto fill = down ? bg.darker(.12f) : over ? bg.brighter(.11f) : bg;
        g.setColour(fill);
        g.fillRoundedRectangle(area, 4);
        if (pairing) {
            g.setColour(accent);
            g.drawRoundedRectangle(area.reduced(1), 4, 2);
            label(g, data->sound ? "Swap print" : "Attach sound", getLocalBounds(), 14, solid ? ground : accent, true,
                  juce::Justification::centred);
            return;
        }
        if (solid) {
            g.setColour(ground.withAlpha(.80f));
            g.drawRoundedRectangle(area.reduced(2.2f), 3, 1.2f);
        }
        if (onLine) {
            g.setColour(hue);
            g.fillRoundedRectangle(0.f, 3.f, 2.f, area.getHeight() - 6.f, 1.f);
        }
        if (lit || focused || hasKeyboardFocus(true)) {
            g.setColour(hasKeyboardFocus(true) ? ink : hue.withAlpha(audible ? .9f : .55f));
            g.drawRoundedRectangle(area.reduced(.95f), 4, solid ? 2.f : 1.7f);
        }
        if (!data) {
            if (writes) {
                juce::Path edge, dashed;
                edge.addRoundedRectangle(area.reduced(1.5f), 3);
                const float dashes[]{4.f, 3.f};
                juce::PathStrokeType(1.2f).createDashedStroke(dashed, edge, dashes, 2);
                g.setColour(hue.withAlpha(.8f));
                g.fillPath(dashed);
            }
            label(g, writes ? "Writes here" : getButtonText(), getLocalBounds(), 13,
                  writes || focused || over ? hue : quiet, writes || focused, juce::Justification::centred);
            return;
        }
        juce::Colour fg = solid ? ground : lit || onLine ? hue : muted;
        if (!audible && !solid)
            fg = fg.withAlpha(.6f);
        if (lit) {
            g.setColour(fg);
            g.drawLine(8, 11, 11, 14, 1.7f);
            g.drawLine(11, 14, 16, 8, 1.7f);
        }
        if (data->sound) {
            g.setColour(solid ? fg : data->use == SoundUse::local ? muted : accent);
            int x = getWidth() - 53;
            for (int h : {2, 4, 7, 3, 5, 2}) {
                g.drawVerticalLine(x, 11.f - h, 11.f + h);
                x += 2;
            }
        }
        int left = lit ? 22 : 9;
        if (sent) {
            // An arrow out of the cell: this clip goes with the request.
            const float x = float(left), y = 11.f;
            g.setColour(fg);
            g.drawLine(x, y + 4, x + 7, y - 3, 1.5f);
            g.drawLine(x + 2.5f, y - 3, x + 7.6f, y - 3, 1.5f);
            g.drawLine(x + 7, y - 3.6f, x + 7, y + 1.5f, 1.5f);
            left += 13;
        }
        label(g, getButtonText(), {left, 2, getWidth() - left - 38 - (data->sound ? 17 : 0), 18}, 13, fg, lit);
        label(g, juce::String(data->bars) + " b", {getWidth() - 39, 2, 31, 18}, 12, lit ? fg : quiet, solid,
              juce::Justification::centredRight);
        g.setColour(solid ? ground.withAlpha(.82f) : hue.withAlpha((lit ? .96f : .58f) * (audible ? 1.f : .38f)));
        auto box = getLocalBounds().reduced(9, 0).withTrimmedTop(getHeight() > 36 ? 22 : 19).withTrimmedBottom(5);
        if (!data->audio.empty())
            wave(g, *data, box);
        else {
            int hi = 0, lo = 127;
            for (auto n : data->notes) {
                hi = std::max(n.pitch, hi);
                lo = std::min(n.pitch, lo);
            }
            float scale = float(box.getWidth()) / data->ticks();
            for (auto n : data->notes) {
                float x = box.getX() + n.tick * scale;
                float y = box.getY() + (hi - n.pitch) * float(box.getHeight() - 2) / std::max(1, hi - lo);
                g.fillRect(x, y, std::max(1.6f, n.length * scale - .4f), 1.65f);
            }
        }
        paintOrigin(g, getLocalBounds(), origin, fill,
                    (solid           ? ground.withAlpha(.8f)
                     : lit || onLine ? hue
                                     : quiet)
                        .withMultipliedAlpha(audible ? 1.f : .6f));
    }
};

// The parts, five to a page, each with its source, its landing and four of its takes. A part's name opens its
// settings; under the last part, + Part adds the next one there, and an empty project offers the example.
class Arrangement final : public Zone {
  public:
    struct Row {
        juce::TextButton title, mute, solo;
        Cell cells[6];
    };
    juce::TextButton earlier, later, prev, next, addPart, example;
    Row rows[maxLanes];

    Arrangement(const Song& song, const int& takePage) : view(song), page(takePage) {
        button(earlier, "Previous parts").setButtonText("<");
        button(later, "Next parts").setButtonText(">");
        button(prev, "Previous takes").setButtonText("<");
        button(next, "Next takes").setButtonText(">");
        button(addPart, "Add part").setButtonText("+  Part");
        addPart.setTooltip("Add a part under the last one and name it");
        for (auto* b : {&addPart, &example}) {
            b->setColour(juce::TextButton::buttonColourId, ground);
            b->setColour(juce::TextButton::textColourOffId, muted);
        }
        button(example, "Load example").setButtonText("Try example");
        example.setTooltip("Open a four-part example project. Undo returns to this one.");
        for (int i = 0; i < maxLanes; ++i) {
            auto& row = rows[i];
            const juce::String id = juce::String(i + 1) + " ";
            button(row.title, id + "lane").setColour(juce::TextButton::buttonColourId, ground);
            button(row.mute, id + "Mute");
            button(row.solo, id + "Solo");
            row.mute.setButtonText("M");
            row.solo.setButtonText("S");
            for (int j = 0; j < 6; ++j) {
                auto& cell = row.cells[j];
                button(cell, id + (j == 0   ? juce::String("A")
                                   : j == 1 ? juce::String("B")
                                            : "Take " + juce::String(j - 1)));
                cell.hue = hues[i];
                cell.setBufferedToImage(true);
            }
        }
    }
    int first() const { return view.focus / 5 * 5; }
    int last() const { return std::min(view.count(), first() + 5); }
    int rowHeight() const { return view.count() >= 5 ? 36 : 44; }
    // Every part keeps a place on its page, so only the parts of the page with the focused part show.
    void showPage() {
        layout();
        for (int i = 0; i < maxLanes; ++i) {
            const bool shown = i >= first() && i < last();
            for (auto* c : std::initializer_list<juce::Component*>{&rows[i].title, &rows[i].solo, &rows[i].mute})
                c->setVisible(shown);
            for (auto& cell : rows[i].cells)
                cell.setVisible(shown);
        }
        addPart.setVisible(last() == view.count() && view.count() < maxLanes);
        example.setVisible(
            std::ranges::none_of(view.lanes, [](const Lane& l) { return l.a || l.b || !l.takes.empty(); }));
    }
    // A part's name with its mute and solo, which its settings open beside, in the editor's design.
    juce::Rectangle<int> partOf(int part) const {
        return rows[part].title.getBounds().getUnion(rows[part].solo.getBounds());
    }

  private:
    void layout() override {
        const int h = rowHeight();
        place(earlier, {112, 4, 22, 23});
        place(later, {137, 4, 22, 23});
        place(prev, {1108, 4, 28, 23});
        place(next, {1140, 4, 28, 23});
        const int foot = 32 + h * std::max(1, last() - first()) + 2;
        place(addPart, {27, foot, 118, 22});
        place(example, {1050, foot, 118, 22});
        juce::Grid clips;
        clips.templateColumns.insertMultiple(0, juce::Grid::TrackInfo(juce::Grid::Px(154)), 6);
        clips.templateRows.insertMultiple(0, juce::Grid::TrackInfo(juce::Grid::Px(h - 4)), 5);
        clips.columnGap = clips.rowGap = juce::Grid::Px(4);
        for (int i = 0; i < maxLanes; ++i) {
            auto& row = rows[i];
            const int y = 32 + h * (i % 5);
            auto put = [&](juce::Component& c, int x, int w, int top, int height) {
                place(c, {x, y + top, w, height});
            };
            put(row.title, 27, 126, 0, h - 20);
            put(row.solo, 186, 23, (h - 26) / 2, 22);
            put(row.mute, 160, 23, (h - 26) / 2, 22);
            for (int j = 0; j < 6; ++j)
                clips.items.add(juce::GridItem(row.cells[j]).withArea(i % 5 + 1, j + 1));
        }
        clips.performLayout(at({226, 32, 6 * 154 + 5 * 4, 5 * h - 4}));
    }
    void draw(juce::Graphics& g) override {
        auto head = [&](juce::String text, int x, int w, juce::Colour colour = muted) {
            heading(g, text, {x, 0, w, 32}, colour);
        };
        auto& focus = view.lane();
        g.setColour(hues[view.focus].withAlpha(.07f));
        g.fillRoundedRectangle(21, 31 + rowHeight() * (view.focus % 5), 195, rowHeight() - 2, 4);
        const auto steps = focus.chain(focus.pick);
        auto onLine = [&](int slot) { return std::find(steps.begin(), steps.end(), slot) != steps.end(); };
        auto column = [&](int slot) { return slot < 2 ? slot : slot - page; };
        auto shown = [&](int slot) { return slot < 2 || (column(slot) >= 2 && column(slot) < 6); };
        for (int slot : steps)
            if (slot != focus.pick && shown(slot)) {
                g.setColour(hues[view.focus].withAlpha(.5f));
                g.fillRect(227 + column(slot) * 158, 26, 152, 1);
            }
        if (shown(focus.pick)) {
            g.setColour(hues[view.focus]);
            g.fillRoundedRectangle(227 + column(focus.pick) * 158, 26, 152, 2, 1);
        }
        head("Parts   " + juce::String(first() + 1) + "-" + juce::String(last()) + " / " + juce::String(view.count()),
             22, 103);
        for (int slot = 0; slot < 2; ++slot) {
            const juce::String heading = slot == 0 ? "A    /    Source" : "B    /    Landing";
            head(heading, 233 + slot * 158, 143, onLine(slot) && slot != focus.pick ? hues[view.focus] : muted);
        }
        for (int j = 0; j < 4; ++j) {
            const int slot = page + j + 2;
            auto title = "Take    " + juce::String(slot - 1).paddedLeft('0', 2);
            const juce::Rectangle<int> box{549 + j * 158, 0, j < 3 ? 143 : 80, 32};
            if (focus.pick == slot && steps.size() > 1) {
                juce::StringArray names;
                for (int step : steps)
                    names.add(stepName(step).toUpperCase());
                heading(g, chainText(names, font(12, true), float(box.getWidth())), box, hues[view.focus]);
            } else
                head(title, 549 + j * 158, 98, focus.pick == slot || onLine(slot) ? hues[view.focus] : muted);
        }
        for (int i = first(); i < last(); ++i) {
            g.setColour(hues[i].withAlpha(view.focus == i ? 1.f : .3f));
            g.fillRect(22, 36 + (i % 5) * rowHeight(), view.focus == i ? 3 : 1, rowHeight() - 12);
            auto& track = view.lanes[i];
            juce::String value = !track.selected() ? "EMPTY"
                                 : track.pick == 0 ? "A"
                                 : track.pick == 1 ? "B"
                                                   : "TAKE  " + juce::String(track.pick - 1).paddedLeft('0', 2);
            label(g, value, {27, 10 + (i % 5 + 1) * rowHeight(), 126, 17}, 11,
                  view.focus == i   ? hues[i]
                  : view.audible(i) ? muted
                                    : quiet,
                  view.focus == i, juce::Justification::centred);
        }
    }
    const Song& view;
    const int& page;
};
} // namespace afterbar
