// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "InstrumentSound.h"
#include "Zone.h"

namespace afterbar {
// The project's commands, the parts, MIDI out and the account, in one row beside the wordmark.
class TopBar final : public Zone {
  public:
    juce::TextButton fresh, open, save, example, undo, redo, account, detect, addPart, editPart, routing;
    juce::ComboBox destination;
    ExportButton allMidi;

    TopBar() {
        button(fresh, "New");
        button(open, "Open");
        button(save, "Save");
        button(allMidi, "Band MIDI").setButtonText("Drag all MIDI");
        button(example, "Load example").setButtonText("Try example");
        button(undo, "Undo");
        button(redo, "Redo");
        button(account, "OpenAI");
        button(detect, "Identify parts")
            .setTooltip(
                "Select an audio cell. Identify possible instruments and their sound before splitting the mix.");
        button(addPart, "Add part").setButtonText("+  Part");
        addPart.setColour(juce::TextButton::textColourOffId, accent);
        button(editPart, "Edit part");
        menu(destination, "MIDI out", {"MIDI out   /   Off", "MIDI out   /   Focus", "MIDI out   /   All"})
            .setTooltip("Focus loops one part. All sends every audible MIDI part. Open Help for routing.");
        button(routing, "Routing").setButtonText("Help");
        routing.setTooltip("Audio and MIDI routing for your DAW.");
    }

  private:
    // The commands are grouped by what they do, so the gaps between groups differ.
    void layout() override {
        for (auto [c, x, w] : {std::tuple<juce::Component*, int, int>{&fresh, 191, 42},
                               {&open, 236, 46},
                               {&save, 285, 44},
                               {&allMidi, 333, 96},
                               {&example, 434, 86},
                               {&undo, 526, 46},
                               {&redo, 575, 46},
                               {&addPart, 624, 85},
                               {&editPart, 713, 78},
                               {&destination, 797, 125},
                               {&detect, 927, 102},
                               {&account, 1034, 78},
                               {&routing, 1117, 53}})
            place(*c, {x, 0, w, 28});
    }
};
} // namespace afterbar
