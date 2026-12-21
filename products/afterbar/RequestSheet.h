// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Sheet.h"
#include "SoundMap.h"

namespace afterbar {
// Every clip a request sends, set against the bars it writes: what came before them, what plays during them and what
// they land on, a row a part. A part left out shows as left out.
class RequestPicture final : public juce::Component {
  public:
    static constexpr int rowHeight = 24, names = 150;
    struct Block {
        juce::String text;
        bool written = false, audio = false;
    };
    struct Row {
        int lane;
        juce::String name;
        bool left = false;
        std::array<std::vector<Block>, 3> cells;
    };
    // The rows a picture of this many would show, the last standing for those that do not fit.
    int show(const Song& song, const Route& route, int most) {
        using Kind = Route::Item::Kind;
        rows.clear();
        const bool after = song.mode == Mode::continuation || song.mode == Mode::bridge;
        juce::StringArray said;
        for (int i = 0; i < song.count(); ++i) {
            const auto& lane = song.lanes[size_t(i)];
            Row row{i, lane.name};
            juce::StringArray parts;
            for (const auto& item : route.items) {
                if (item.lane != i)
                    continue;
                const int column = item.kind == Kind::landing ? 2 : item.kind == Kind::source && after ? 0 : 1;
                const bool heard = !item.clip->audio.empty();
                const auto bars = juce::String(item.clip->bars) + (item.clip->bars == 1 ? " bar" : " bars");
                const juce::String text = stepName(item.slot) + juce::String::fromUTF8(" \xc2\xb7 ") +
                                          (item.kind == Kind::reference ? juce::String("recording")
                                           : heard                      ? bars + " audio"
                                                                        : bars);
                row.cells[size_t(column)].push_back({text, false, heard || route.sends(i, item.clip)});
                parts.add(slotName(item.slot) + juce::StringArray{" before", " during", " after"}[column]);
            }
            if (route.includes(i)) {
                const juce::String bars = song.mode == Mode::vary
                                              ? juce::String(variationCount) + " takes"
                                              : juce::String(route.bars) + (route.bars == 1 ? " bar" : " bars");
                row.cells[1].push_back({"writes " + bars, true});
                parts.add("writes " + bars);
            }
            row.left = parts.isEmpty();
            if (row.left && !lane.selected())
                continue;
            said.add(row.name + ": " + (row.left ? juce::String("left out") : parts.joinIntoString(", ")));
            rows.push_back(std::move(row));
        }
        hidden = std::max(0, int(rows.size()) - most);
        if (hidden)
            rows.resize(size_t(most - 1)), ++hidden;
        setTitle("What the model gets");
        setDescription(said.joinIntoString(". "));
        repaint();
        return int(rows.size()) + (hidden ? 1 : 0);
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        const int column = (getWidth() - names) / 3;
        const char* heads[]{"Before", "The bars being written", "After"};
        for (int c = 0; c < 3; ++c)
            heading(g, heads[c], {names + c * column + 4, 0, column - 8, rowHeight}, c == 1 ? ink : muted);
        g.setColour(ink.withAlpha(.05f));
        g.fillRoundedRectangle(float(names + column), float(rowHeight), float(column), float(getHeight() - rowHeight),
                               4);
        int y = rowHeight;
        for (const auto& row : rows) {
            const auto hue = hues[row.lane];
            label(g, row.name, {0, y, names - 8, rowHeight}, 14, row.left ? quiet : hue, !row.left);
            if (row.left)
                label(g, "left out", {names + column + 8, y, column - 16, rowHeight}, 13, quiet);
            for (int c = 0; c < 3; ++c) {
                const auto& blocks = row.cells[size_t(c)];
                auto cell = Rectangle<int>{names + c * column, y, column, rowHeight}.reduced(4, 2);
                const int each =
                    blocks.empty() ? 0 : (cell.getWidth() - 4 * (int(blocks.size()) - 1)) / int(blocks.size());
                for (const auto& block : blocks) {
                    auto box = cell.removeFromLeft(each);
                    cell.removeFromLeft(4);
                    if (block.written) {
                        Path edge, dashed;
                        edge.addRoundedRectangle(box.toFloat().reduced(.5f), 4);
                        const float dashes[]{4.f, 3.f};
                        PathStrokeType(1.2f).createDashedStroke(dashed, edge, dashes, 2);
                        g.setColour(hue);
                        g.fillPath(dashed);
                    } else {
                        g.setColour(hue.withAlpha(.18f));
                        g.fillRoundedRectangle(box.toFloat(), 4);
                    }
                    auto text = box.reduced(7, 0);
                    if (block.audio) {
                        g.setColour(hue);
                        int x = text.removeFromRight(13).getX();
                        for (int h : {2, 4, 6, 3, 5, 2}) {
                            g.drawVerticalLine(x, float(box.getCentreY() - h), float(box.getCentreY() + h));
                            x += 2;
                        }
                    }
                    label(g, block.text, text, 13, hue, block.written);
                }
            }
            y += rowHeight;
        }
        if (hidden)
            label(g, "and " + String(hidden) + " more parts, in the text below", {0, y, getWidth(), rowHeight}, 13,
                  muted);
    }

  private:
    std::vector<Row> rows;
    int hidden = 0;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::image);
    }
};

// What a request sends: the picture of its clips, the text the model reads, and the sound map of aligned recordings
// where there are any.
class RequestSheet final : public Card {
    RequestPicture picture;
    SoundMap map;
    juce::TextEditor list;
    bool mapped = false;
    int top = 0, pictureHeight = 0, listHeight = 0;

  public:
    std::function<void(const Song&, juce::String)> suggest;
    RequestSheet(Sheet& frame, Services& services) : Card(frame), map(services) {
        place(picture, "Request picture", 255, 0, 677, 0);
        place(map, "Sound map", 255, 332, 677, 266);
        map.suggest = [this](juce::String direction) {
            auto original = sheet.song();
            sheet.close();
            suggest(original, direction);
        };
        place(list, "Request text", 255, 305, 677, 217);
        list.setMultiLine(true);
        list.setReadOnly(true);
        list.setFont(font(14));
        list.setIndents(14, 10);
    }
    // Text is the request as the model reads it; the summary says the same to a screen reader with the picture.
    void open(const Song& song, const juce::String& summary, const juce::String& text, const Route& route) {
        mapped = map.prepare(song, route);
        pictureHeight = RequestPicture::rowHeight * (1 + picture.show(song, route, mapped ? 6 : 9));
        listHeight = mapped ? 64 : 200;
        const int height = 108 + pictureHeight + 44 + listHeight + (mapped ? 44 + 266 : 0) + 16 + 42 + 24;
        top = std::max(4, (designHeight - height) / 2);
        list.setText(text, false);
        list.setCaretPosition(0);
        sheet.open(*this, song);
        sheet.setDescription(summary + "\n" + picture.getDescription());
    }
    bool tied() const override { return true; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        map.setVisible(mapped);
        picture.setBounds(255, top + 108, 677, pictureHeight);
        list.setBounds(255, textTop() + 30, 677, listHeight);
        if (mapped)
            map.setBounds(255, list.getBottom() + 44, 677, 266);
        cancel.setVisible(false);
        apply.setButtonText("Done");
        apply.setBounds(782, footer(), 150, 42);
    }
    void accept() override { sheet.close(); }
    void collect() override {
        if (isVisible() && map.isVisible())
            map.collect();
    }
    void hidden() override { map.reset(); }
    void closed(bool) override { map.reset(); }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        paintCard(g, {217.f, float(top), 758.f, float(footer() + 42 + 24 - top)}, 13);
        heading(g, "Request", {255, top + 21, 677, 25}, accent);
        headline(g, "What the model gets", {254, top + 48, 678, 46});
        heading(g, "The text the model reads", {255, textTop(), 677, 26}, accent);
        if (mapped) {
            heading(g, "Sound map", {255, list.getBottom() + 8, 280, 32}, accent);
            label(g, "Aligned recordings only", {537, list.getBottom() + 8, 395, 32}, 14, muted, false,
                  Justification::centredRight);
        }
        label(g, "Sent only with a request.", {255, footer(), 510, 42}, 16, ink);
    }

  private:
    int textTop() const { return top + 108 + pictureHeight + 14; }
    int footer() const { return textTop() + 30 + listHeight + (mapped ? 44 + 266 : 0) + 16; }
};
} // namespace afterbar
