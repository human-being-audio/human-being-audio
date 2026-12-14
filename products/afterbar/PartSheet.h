// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Sheet.h"

namespace afterbar {
// Adds a part or edits the focused one: its name, voicing and the part it arpeggiates.
class PartSheet final : public Card {
    using String = juce::String;
    juce::TextEditor name;
    juce::ComboBox role, arp;
    juce::TextButton remove;
    bool adding = false, confirming = false;
    String description, error;
    void fail(String message) {
        error = message;
        sheet.setDescription(message);
        repaint();
    }
    void show(bool add, const Song& s) {
        adding = add;
        sheet.open(*this, s);
    }

  public:
    std::function<void(Song)> commit;
    std::function<void(drums::Kit)> kitChosen;
    explicit PartSheet(Sheet& frame) : Card(frame) {
        place(name, "Part name", 334, 363, 524, 36);
        name.setFont(font(16));
        name.setIndents(10, 9);
        name.setInputRestrictions(24);
        name.setTextToShowWhenEmpty("e.g. Muted trumpet", muted);
        name.onReturnKey = [this] {
            if (sheet.showing(*this))
                accept();
        };
        place(role, "Part voice", 334, 437, 209);
        addVoices(role);
        place(arp, "Arpeggiate", 557, 437, 301);
        arp.onChange = [this] {
            if (arp.getSelectedId() > 1)
                role.setSelectedId(2, juce::dontSendNotification);
        };
        place(remove, "Remove part", 334, 519, 142).setButtonText("Remove part");
        remove.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        remove.setColour(juce::TextButton::textColourOffId, hues[0]);
        remove.onClick = [this] {
            if (!confirming) {
                confirming = true;
                remove.setButtonText("Confirm removal");
                fail("Removes this part and all its takes. Undo restores them.");
                return;
            }
            auto s = sheet.song();
            s.removePart(s.focus);
            sheet.close();
            commit(std::move(s));
        };
    }
    void add(const Song& s) { show(true, s); }
    void edit(const Song& s) { show(false, s); }
    void prepare(juce::TextButton& apply, juce::TextButton&) override {
        using namespace juce;
        const auto& layout = sheet.song();
        confirming = false;
        error.clear();
        description = adding ? "Name the instrument or its job in the music. You can change it later."
                             : String(layout.lane().character);
        if (description.isEmpty())
            description = "Change the instrument name or how its notes are voiced.";
        name.setText(adding ? "" : String(layout.lane().name), false);
        role.setSelectedId(adding ? 1 : voiceItem(layout.lane()), dontSendNotification);
        arp.clear(dontSendNotification);
        arp.addItem("No arpeggio", 1);
        for (int i = 0; i < layout.count(); ++i)
            if (adding || i != layout.focus)
                arp.addItem("Follow " + String(layout.lanes[i].name), i + 2);
        arp.setSelectedId(adding ? 1 : 2 + layout.lane().arpSource, dontSendNotification);
        apply.setButtonText(adding ? "Add part" : "Save changes");
        remove.setButtonText("Remove part");
        remove.setVisible(!adding && layout.count() > 1);
    }
    bool focus() override {
        name.grabKeyboardFocus();
        return true;
    }
    void accept() override {
        auto text = name.getText().trim().toStdString();
        if (text.empty() || text.size() > 100) {
            fail("Enter a short part name.");
            return;
        }
        auto layout = sheet.song();
        const int item = role.getSelectedId();
        int source = arp.getSelectedId() - 2;
        const bool chosen = adding || item != voiceItem(layout.lane());
        if (adding) {
            layout.addPart(text, itemVoice(item), source);
            layout.focus = layout.count() - 1;
            layout.mode = Mode::part;
            useVoice(layout.lane(), item);
        } else {
            auto& l = layout.lane();
            l.name = text;
            useVoice(l, item);
            l.arpSource = source;
        }
        sheet.close();
        commit(std::move(layout));
        if (auto kit = itemKit(item); kit && chosen && kitChosen)
            kitChosen(*kit);
    }
    void paint(juce::Graphics& g) override {
        paintPrompt(g, adding ? "Add a part" : "Edit part", description);
        label(g, "PART NAME", {334, 343, 520, 19}, 11, accent, true);
        label(g, "VOICING", {334, 411, 200, 20}, 11, muted, true);
        label(g, "ARPEGGIATE FROM", {557, 411, 250, 20}, 11, muted, true);
        paintFootnote(g, error, error.isEmpty() ? muted : hues[0]);
    }
};
} // namespace afterbar
