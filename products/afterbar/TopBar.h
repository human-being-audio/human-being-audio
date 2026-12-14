// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Zone.h"

namespace afterbar {
// The song's row beside the wordmark: the project's file commands, Undo and Redo, the song's tempo and meter, and at
// the right MIDI out, the account and Help.
class TopBar final : public Zone {
  public:
    juce::TextButton fresh, open, save, undo, redo, account, detect, routing;
    juce::TextEditor tempo, meter;
    juce::ComboBox destination;

    TopBar() {
        button(fresh, "New");
        button(open, "Open");
        button(save, "Save");
        button(undo, "Undo");
        button(redo, "Redo");
        field(tempo, "Tempo", "BPM", 7, "0123456789.").setTooltip("Song tempo in BPM");
        field(meter, "Meter", "4/4", 5, "0123456789/").setTooltip("Song meter, such as 4/4 or 6/8");
        menu(destination, "MIDI out", {"MIDI out   /   Off", "MIDI out   /   Focus", "MIDI out   /   All"})
            .setTooltip("Focus loops one part. All sends every audible MIDI part. Open Help for routing.");
        button(detect, "Identify parts")
            .setTooltip(
                "Select an audio cell. Identify possible instruments and their sound before splitting the mix.");
        button(account, "OpenAI");
        button(routing, "Routing").setButtonText("Help");
        routing.setTooltip("Audio and MIDI routing for your DAW, and the example project.");
    }

  private:
    struct Slot {
        juce::Component* control;
        int width, gap;
    };
    int bpm = 0;
    // The song's commands run from the wordmark and the rest from the right edge, each after the gap before it, so a
    // command added to or taken from either list moves only those after it.
    void layout() override {
        int x = 191;
        for (auto [c, w, gap] : {Slot{&fresh, 55, 0}, Slot{&open, 55, 3}, Slot{&save, 55, 3}, Slot{&undo, 53, 14},
                                 Slot{&redo, 53, 3}, Slot{&tempo, 60, 14}, Slot{&meter, 46, 36}}) {
            x += gap;
            place(*c, {x, 0, w, 28});
            x += w;
        }
        bpm = tempo.getRight() - at({}).getX();
        x = 1170;
        for (auto [c, w, gap] :
             {Slot{&routing, 53, 0}, Slot{&account, 78, 5}, Slot{&detect, 102, 5}, Slot{&destination, 125, 5}}) {
            x -= gap + w;
            place(*c, {x, 0, w, 28});
        }
    }
    void draw(juce::Graphics& g) override { label(g, "BPM", {bpm + 5, 0, 30, 28}, 12, muted); }
};
} // namespace afterbar
