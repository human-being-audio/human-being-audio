// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Sheet.h"
#include <hba/core/note_name.h>

namespace afterbar {
class KitEditor final : public juce::Component {
    using String = juce::String;
    using Button = juce::TextButton;
    struct Row {
        juce::TextEditor number;
        Button lower, raise, reset;
    };
    static constexpr int visible = 8;
    std::array<Row, visible> rows;
    Button prev, next, clear;
    std::vector<int> keys;
    std::array<int, 128> hits{};
    Lane lane;
    drums::Map draft;
    int first = 0;
    String warning;
    int source(int row) const { return keys.at(first + row); }
    void validate() {
        warning.clear();
        for (int i = 0; i < visible; ++i) {
            if (first + i >= int(keys.size()))
                break;
            auto text = rows[i].number.getText();
            int input = source(i);
            int value = text.getIntValue();
            if (text.isNotEmpty() && value <= 127 && draft.output(input) != value)
                draft.custom[input] =
                    static_cast<std::int8_t>(value == drums::destination(draft.kit, input) ? -1 : value);
            rows[i].lower.setEnabled(draft.output(input) != 0);
            rows[i].raise.setEnabled(draft.output(input) != 127);
            const bool bad = value > 127 || (text.isEmpty() && draft.output(input) >= 0);
            const auto col = bad || draft.output(input) < 0 ? hues[0] : draft.custom[input] >= 0 ? accent : line;
            rows[i].number.setColour(juce::TextEditor::outlineColourId, col);
            rows[i].reset.setEnabled(draft.custom[input] >= 0 || bad);
            if (bad)
                warning = "Enter a MIDI key from 0 to 127.";
        }
        prev.setEnabled(warning.isEmpty() && first > 0);
        next.setEnabled(warning.isEmpty() && first + visible < int(keys.size()));
        clear.setEnabled(draft != drums::Map{draft.kit} || warning.isNotEmpty());
        if (warning.isEmpty()) {
            try {
                for (int slot = 0; slot < 2 + int(lane.takes.size()); ++slot)
                    if (auto c = lane.at(slot))
                        outputNotes(*c, draft, [](Note) {});
            } catch (const std::exception& e) {
                warning = e.what();
            }
        }
        setDescription(warning);
        valid(warning.isEmpty());
        repaint();
    }
    void updateRow(int i) {
        auto input = source(i), out = draft.output(input);
        auto& r = rows[i];
        r.number.setText(out < 0 ? String{} : String(out), false);

        r.number.setTitle("Output for source " + String(input));
    }
    void show() {
        for (int i = 0; i < visible; ++i) {
            bool used = first + i < int(keys.size());
            auto& r = rows[i];
            r.number.setVisible(used);
            for (auto* b : {&r.lower, &r.raise, &r.reset})
                b->setVisible(used);
            if (used)
                updateRow(i);
        }
        validate();
    }
    void change(int row, int value) {
        int key = source(row);
        if (value >= -1 && value <= 127) {
            draft.custom[key] = static_cast<std::int8_t>(value == drums::destination(draft.kit, key) ? -1 : value);
            updateRow(row);
        }
        validate();
    }

  public:
    std::function<void(bool)> valid;
    KitEditor() {
        using namespace juce;
        auto place = [&](Component& c, String id, int x, int y, int w, int h = 32) {
            addAndMakeVisible(c);
            c.setComponentID(id);
            c.setName(id);
            c.setBounds(x, y, w, h);
        };
        auto button = [&](Button& b, String id, String text, int x, int y, int w, std::function<void()> fn) {
            place(b, id, x, y, w);
            b.setButtonText(text);
            b.onClick = std::move(fn);
            b.setMouseCursor(MouseCursor::PointingHandCursor);
        };
        button(clear, "Reset overrides", "Reset all", 761, 57, 97, [this] {
            draft = drums::Map{draft.kit};
            show();
        });
        for (int i = 0; i < visible; ++i) {
            auto& row = rows[i];
            int y = 159 + i * 48;
            String id = String(i + 1);
            auto nudge = [this, i](int delta) {
                int key = source(i), out = draft.output(key);
                change(i, std::clamp((out < 0 ? key : out) + delta, 0, 127));
            };
            button(row.lower, "Lower " + id, "-", 403, y, 34, [nudge] { nudge(-1); });
            button(row.raise, "Raise " + id, "+", 511, y, 34, [nudge] { nudge(1); });
            button(row.reset, "Reset " + id, "Reset", 784, y, 74, [this, i] { change(i, -1); });
            place(row.number, "Output " + id, 441, y, 66);
            row.number.setFont(font(17, true));
            row.number.setJustification(Justification::centred);
            row.number.setInputRestrictions(3, "0123456789");
            row.number.setTextToShowWhenEmpty("Set", hues[0]);
            row.number.setSelectAllWhenFocused(true);
            row.number.setEscapeAndReturnKeysConsumed(false);
            row.number.onTextChange = [this] {
                if (isVisible())
                    validate();
            };
        }
        button(prev, "Previous notes", "<", 27, 550, 40, [this] {
            validate();
            if (prev.isEnabled()) {
                first -= visible;
                show();
            }
        });
        button(next, "Next notes", ">", 152, 550, 40, [this] {
            validate();
            if (next.isEnabled()) {
                first += visible;
                show();
            }
        });
    }
    void open(const Lane& l) {
        lane = l;
        draft = l.kit;
        first = 0;
        hits.fill(0);
        for (int slot = 0; slot < 2 + int(lane.takes.size()); ++slot)
            if (auto c = lane.at(slot))
                for (auto n : c->notes)
                    ++hits[n.pitch];
        keys.clear();
        for (int i = 0; i < 128; ++i)
            if (hits[i] || draft.custom[i] >= 0 || drums::padFor(i) >= 0)
                keys.push_back(i);
        std::stable_partition(keys.begin(), keys.end(), [this](int key) { return hits[key] > 0; });
        show();
    }
    bool ready() {
        validate();
        return warning.isEmpty();
    }
    const drums::Map& result() const { return draft; }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        g.setColour(panel);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 12);
        g.setColour(line.brighter(.16f));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(.5f), 12, 1);
        label(g, "CUSTOM KEYS     /     CHANNEL " + String(lane.channel), {28, 19, 430, 24}, 14, accent, true);
        label(g, String(lane.name) + "   /   " + kitName(draft.kit), {27, 47, 720, 50}, 32, ink, true);
        label(g, "SOURCE", {28, 108, 188, 30}, 13, muted, true);
        label(g, "HITS", {242, 108, 100, 30}, 13, muted, true);
        label(g, "MIDI KEY", {403, 108, 140, 30}, 13, muted, true, Justification::centred);
        label(g, "DESTINATION", {567, 108, 200, 30}, 13, muted, true);
        int max = *std::max_element(hits.begin(), hits.end());
        for (int i = 0; i < visible && first + i < int(keys.size()); ++i) {
            const int key = source(i), out = draft.output(key), y = 151 + i * 48;
            bool custom = draft.custom[key] >= 0;
            auto fg = hits[key] ? ink : muted;
            g.setColour(line);
            g.fillRect(28, y, 830, 1);
            label(g, String(key), {28, y, 42, 48}, 17, fg, true);
            auto name = drums::gmName(key);
            label(g, name.empty() ? "MIDI note" : String(name.data()), {75, y, 160, 48}, 16, fg, true);
            if (hits[key]) {
                label(g, String(hits[key]), {242, y, 51, 48}, 15, fg);
                g.setColour(hues[0]);
                g.fillRoundedRectangle(294.f, float(y + 22), std::max(2.f, 53.f * hits[key] / max), 4, 2);
            }
            g.setColour(muted);
            g.drawArrow({365.f, float(y + 24), 385.f, float(y + 24)}, 1.25f, 7, 6);
            label(g, out < 0 ? "Assign" : String(hba::core::midiNoteName(out)), {566, y, 70, 48}, 17,
                  out < 0 ? hues[0] : accent, true);
            String role;
            int pad = drums::padFor(key);
            if (custom)
                role = "Custom";
            else if (draft.kit == drums::Kit::liveRack)
                role = "Original";
            else if (key == 37 && (draft.kit == drums::Kit::bfd3 || draft.kit == drums::Kit::addictiveDrums))
                role = "Side stick";
            else if (out >= 0 && pad >= 0)
                role = String(drums::kitLaneName(draft.kit, pad).data());
            else if (out >= 0)
                role = String(drums::gmName(key).data());
            label(g, role, {640, y, 134, 48}, 14, custom ? accent : muted, true);
        }
        label(g, String(1 + first / visible) + " / " + String((keys.size() + visible - 1) / visible), {67, 550, 85, 32},
              15, ink, true, Justification::centred);
        label(g, "Custom keys stay when you switch kits. Middle C is MIDI 60 (C4).", {206, 550, 652, 32}, 15, muted,
              false, Justification::centredRight);
        g.setColour(line);
        g.fillRect(28, 597, 830, 1);
        g.setColour(warning.isEmpty() ? muted : hues[0]);
        g.setFont(font(15));
        g.drawFittedText(warning.isEmpty() ? "Maps all takes, A and B for MIDI out and export. The score and local "
                                             "preview keep their original notes."
                                           : warning,
                         28, 608, 508, 62, Justification::centredLeft, 3);
    }
};

// Custom keys for the focused drum part.
class KeysSheet final : public Sheet::Page {
    KitEditor kit;

  public:
    std::function<void(const Song&, const drums::Map&)> assign;
    explicit KeysSheet(Sheet& frame) : Page(frame) {
        kit.setName("Drum assignments");
        kit.setComponentID("Drum assignments");
        kit.setBounds(153, 70, 886, 680);
        kit.valid = [this](bool ok) { sheet.apply.setEnabled(ok); };
        frame.add(*this);
    }
    juce::Component& body() override { return kit; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        kit.open(sheet.song().lane());
        apply.setBounds(859, 689, 152, 41);
        cancel.setBounds(740, 689, 108, 41);
        apply.setButtonText("Apply keys");
    }
    void accept() override {
        if (!kit.ready())
            return;
        auto selection = kit.result();
        auto original = sheet.song();
        sheet.close();
        assign(original, selection);
    }
};
} // namespace afterbar
