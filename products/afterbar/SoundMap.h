// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Compose.h"
#include "Roll.h"

namespace afterbar {
class SoundMap final : public juce::Component {
    using String = juce::String;
    struct Row {
        Source clip;
        String name;
        int lane;
        bool against;
    };
    std::vector<Row> rows;
    Services& services;
    juce::ComboBox source;
    juce::TextButton prev, next, add;
    std::future<SpaceMap> analysis;
    SpaceMap map;
    String message, brief, direction;
    int bar = 0, requestedBars = 0, selectedIndex = 0;
    auto& selected() const { return rows.at(size_t(selectedIndex)); }
    void read() {
        if (source.getSelectedItemIndex() < 0 || source.getSelectedItemIndex() >= int(rows.size()))
            return;
        selectedIndex = source.getSelectedItemIndex();
        map = {};
        message = "Measuring sound between notes...";
        analysis = services.run([clip = selected().clip] { return measureSpace(*clip); });
        showBar(0);
    }
    void showBar(int index) {
        if (index < 0 || (index > 0 && index >= map.bars()))
            return;
        bar = index;
        prev.setEnabled(bar > 0);
        next.setEnabled(bar + 1 < map.bars());
        add.setVisible(false);
        if (!map.db.empty()) {
            int count = 0;
            String positions;
            for (auto [start, end] : map.spans(bar)) {
                count += (end - start) / SpaceMap::step;
                positions += ". Ticks " + String(start) + " to " + String(end);
            }
            auto& row = selected();
            auto desc = "Bar " + String(map.firstBar + bar + 1) + "   /   " + String(row.clip->bars);
            message = String(count) + " of " + String(map.columns) + " sixteenths are quiet";
            setDescription(row.name + ". " + desc + ". " + message + positions);
            if (row.against && bar + map.firstBar < requestedBars && count > 0) {
                direction = "Answer " + row.name + " in the quieter gaps. Leave room for the sound to decay.";
                add.setVisible(true);
                add.setEnabled(!brief.contains(direction) && brief.length() + 1 + direction.length() <= 500);
                add.setTooltip(brief.contains(direction) ? "Already in your brief."
                               : add.isEnabled()         ? "Append this to your brief without generating. " + direction
                                                         : "Shorten the brief first. It holds 500 characters.");
            }
        } else
            setDescription(message);
        repaint();
    }

  public:
    std::function<void(String)> suggest;
    explicit SoundMap(Services& s) : services(s) {
        auto place = [this](juce::Component& c, String name, int x, int y, int w) {
            c.setName(name);
            c.setComponentID(name);
            c.setBounds(x, y, w, 34);
            addAndMakeVisible(c);
        };
        place(source, "Map source", 0, 0, 371);
        source.onChange = [this] { read(); };
        place(prev, "Previous bar", 585, 0, 42);
        place(next, "Next bar", 635, 0, 42);
        prev.setButtonText("<");
        next.setButtonText(">");
        prev.onClick = [this] { showBar(bar - 1); };
        next.onClick = [this] { showBar(bar + 1); };
        place(add, "Add to brief", 505, 223, 172);
        add.setColour(juce::TextButton::textColourOffId, accent);
        add.setButtonText("Add to brief");
        add.onClick = [this] { suggest(direction); };
    }
    void reset() {
        rows.clear();
        analysis = {};
        map = {};
        source.clear(juce::dontSendNotification);
    }
    bool prepare(const Song& s, const Route& route) {
        reset();
        if (!route.issue.empty())
            return false;
        brief = s.brief;
        requestedBars = route.bars;
        for (auto& item : route.audio) {
            auto& clip = item.source;
            if (!mapsSpace(*clip, s.mode, item.extra))
                continue;
            String name = "Track " + String(item.lane + 1) + " (" + String(s.lanes[item.lane].name) + ")";
            bool against = route.playsAlongside(s.mode, item.lane, item.slot);
            rows.push_back({clip, name, item.lane, against});
            source.addItem(name + "    /    " + slotName(item.slot) +
                               (clip->use == SoundUse::last ? "    /    Last bar" : ""),
                           int(rows.size()));
        }
        if (rows.empty())
            return false;
        source.setSelectedId(1, juce::dontSendNotification);
        read();
        return true;
    }
    void collect() {
        if (!analysis.valid() || analysis.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try {
            map = analysis.get();
            if (map.db.empty())
                message = "No measurable signal. Check this recording before generating.";
        } catch (const std::exception& e) {
            message = String::fromUTF8(e.what());
        }
        showBar(0);
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        if (rows.empty())
            return;
        if (map.db.empty()) {
            label(g, message, {0, 80, 670, 34}, 16, muted);
            return;
        }
        auto& row = selected();
        auto& c = *row.clip;
        int absolute = map.firstBar + bar;
        label(g, "Bar " + String(absolute + 1) + "  /  " + String(c.bars), {378, 0, 196, 34}, 15, ink, true,
              Justification::centredRight);
        const auto colour = hues[row.lane];
        g.setColour(ground);
        g.fillRoundedRectangle(0, 48, 677, 158, 6);
        constexpr float left = 86.f, width = 575.f;
        float cell = width / map.columns;
        const float gap = std::min(3.f, cell * .13f);
        int beatSize = 16 / c.grid.denominator;
        label(g, "BEAT", {13, 54, 67, 22}, 11, quiet, true);
        label(g, c.notes.empty() ? "" : "MIDI", {13, 80, 67, 22}, 11, ink, true);
        label(g, "SOUND", {13, 119, 67, 22}, 11, colour, true);
        label(g, "GAPS", {13, 167, 67, 22}, 11, accent, true);
        for (int i = 0; i < map.columns; ++i) {
            int index = bar * map.columns + i;
            float x = left + i * cell;
            if (i % beatSize == 0) {
                label(g, String(i / beatSize + 1), {int(x), 54, 25, 22}, 12, muted, true);
                g.setColour(line);
                g.drawVerticalLine(int(x), 79, 188);
            }
            float h = std::clamp(58.f + map.db[index] * 1.6f, 2.f, 58.f);
            g.setColour(map.quiet(index) ? line : colour.withAlpha(.85f));
            g.fillRect(x + gap * .5f, 162.f - h, cell - gap, h);
            g.setColour(map.quiet(index) ? accent : line);
            g.fillRect(x + gap * .5f, 175.f, cell - gap, 7.f);
        }
        int begin = absolute * c.grid.ticks();
        for (auto& n : c.notes) {
            int a = std::max(0, n.tick - begin), b = std::min(c.grid.ticks(), n.tick + n.length - begin);
            if (b <= a)
                continue;
            g.setColour(ink.withAlpha(.4f + .6f * n.velocity / 127.f));
            g.fillRect(left + width * a / c.grid.ticks(), 87.f, std::max(1.f, width * (b - a) / c.grid.ticks() - 1.f),
                       6.f);
        }
        label(g, message, {0, 211, 500, 28}, 16, ink, true);
        label(g, "Mint marks sound at least " + juce::String(-SpaceMap::threshold) + " dB below the loudest sixteenth.",
              {0, 237, 504, 24}, 14, muted);
    }
};
} // namespace afterbar
