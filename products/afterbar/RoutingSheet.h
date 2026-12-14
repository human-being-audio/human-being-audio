// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Sheet.h"

namespace afterbar {
// How to route audio and MIDI to and from Afterbar in the player's DAW.
class RoutingSheet final : public Card {
    juce::ComboBox host;
    juce::TextButton example;

  public:
    std::function<void(int)> selectHost;
    // The example project is offered here as well as on an empty project.
    std::function<void()> tryExample;
    explicit RoutingSheet(Sheet& frame) : Card(frame) {
        place(host, "DAW", 682, 190, 263, 42);
        for (int i = 0; i < int(std::size(guides)); ++i)
            host.addItem(guides[i].host, i + 1);
        host.onChange = [this] { repaint(); };
        place(example, "Try example", 247, 590, 139, 40).setButtonText("Try example");
        example.setTooltip("Open a four-part example project. Undo returns to this one.");
        example.onClick = [this] {
            sheet.close();
            if (tryExample)
                tryExample();
        };
    }
    void help(int index) {
        host.setSelectedId(index + 1, juce::dontSendNotification);
        sheet.open(*this, {});
    }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        apply.setButtonText("Done");
        apply.setBounds(806, 590, 139, 40);
        cancel.setVisible(false);
    }
    void accept() override {
        selectHost(host.getSelectedId() - 1);
        sheet.close();
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        const auto& guide = guides[host.getSelectedId() - 1];
        paintCard(g, {207, 147, 778, 525}, 12, .16f);
        label(g, host.getSelectedId() == standaloneGuide + 1 ? "SETUP    /    APP" : "SETUP    /    VST3",
              {247, 172, 364, 20}, 14, accent, true);
        label(g, "Routing", {246, 193, 371, 47}, 33, ink, true);
        int y = 257;
        auto section = [&](String title, String text) {
            g.setColour(line);
            g.fillRect(247, y, 698, 1);
            label(g, title, {247, y, 145, 77}, 16, accent, true);
            g.setFont(font(17));
            g.setColour(ink);
            g.drawFittedText(text, 395, y + 2, 550, 74, Justification::centredLeft, 3, .97f);
            y += 78;
        };
        section("Record audio", guide.audio);
        section("Record MIDI", guide.midi);
        section("MIDI out", guide.output);
        section("Separate parts", guide.tracks);
        label(g, "This guide only changes the routing hints in Afterbar.", {400, 589, 400, 41}, 15, muted);
    }
};
} // namespace afterbar
