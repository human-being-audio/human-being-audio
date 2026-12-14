// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "InstrumentSound.h"
#include "Sheet.h"

namespace afterbar {
// Records the instrument playing the selected clip, with the steps for the player's DAW and the input's level.
class PrintSheet final : public Card {
    juce::ComboBox length;
    int guide = 0;
    float level = 0;

  public:
    ExportButton dragClip;
    std::function<void(const Song&, int)> print;
    explicit PrintSheet(Sheet& frame) : Card(frame) {
        place(length, "Print length", 255, 555, 207, 45);
        place(dragClip, "Drag print MIDI", 741, 299, 191, 40);
        dragClip.setButtonText("Drag clip MIDI");
        dragClip.setColour(juce::TextButton::textColourOffId, accent);
        dragClip.setTooltip("Drag this clip to your instrument. Click to save a MIDI file.");
    }
    void open(const Song& s, int hostGuide) {
        guide = hostGuide;
        level = 0;
        sheet.open(*this, s);
    }
    void inputLevel(float peak) {
        if (peak == level)
            return;
        level = peak;
        repaint(245, 450, 700, 62);
    }
    bool tied() const override { return true; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        using namespace juce;
        auto c = sheet.song().lane().selected();
        length.clear(dontSendNotification);
        length.addItem("Full clip   /   " + String(c->bars) + (c->bars == 1 ? " bar" : " bars"), c->bars);
        if (c->bars > 1)
            length.addItem("One bar of sound", 1);
        length.setSelectedId(c->bars, dontSendNotification);
        cancel.setBounds(638, 555, 99, 45);
        apply.setBounds(747, 555, 185, 45);
        apply.setButtonText("Arm audio print");
        sheet.setDescription(
            "Record the instrument playing this MIDI. Captured sound stays local until you select Last "
            "bar or Full print.");
    }
    void accept() override {
        const int bars = length.getSelectedId();
        auto original = sheet.song();
        sheet.close();
        print(original, bars);
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        const auto& lane = sheet.song().lane();
        auto c = lane.selected();
        bool device = guide == standaloneGuide;
        paintCard(g, {217, 165, 758, 486}, 13, .15f);
        label(g, "INSTRUMENT SOUND    /    " + String(guides[guide].host).toUpperCase(), {255, 187, 665, 25}, 14,
              accent, true);
        label(g, "Print " + String(lane.name) + "   /   " + slotName(lane.pick), {254, 217, 682, 51}, 35, ink, true);
        label(g, "MIDI keeps notes and velocity. The recording adds tone, attack and decay.", {255, 260, 692, 28}, 17,
              muted);
        g.setColour(paper);
        g.fillRoundedRectangle(255, 299, 477, 40, 5);
        label(g,
              String(c->bars) + (c->bars == 1 ? " bar" : " bars") + "     /     " + String(c->grid.bpm) +
                  " BPM     /     " + String(c->grid.numerator) + "/" + String(c->grid.denominator) +
                  "     /     MIDI ch " + String(lane.channel),
              {270, 299, 448, 40}, 16, ink, true);
        auto step = [&](int y, String index, String text) {
            label(g, index, {255, y, 37, 44}, 17, accent, true);
            g.setFont(font(17));
            g.setColour(ink);
            g.drawFittedText(text, 295, y, 636, 44, Justification::centredLeft, 2, .96f);
        };
        step(351, "01",
             device       ? "Choose a loopback or instrument input in Audio/MIDI Settings. Clear Mute audio input. Use "
                            "headphones."
             : guide == 0 ? "Drag the MIDI to a Live track with your instrument. Place Afterbar after it, or use Audio "
                            "From on a separate track with Post FX and Monitor In."
                          : String(guides[guide].audio) + " Drag this MIDI to the instrument.");
        step(403, "02",
             device ? "Arm here and play the clip into that input after the count-in. The internal preview is excluded."
                    : "Stop playback. Line up the clip on a downbeat, match the tempo and meter, then arm here and "
                      "play from that bar.");
        label(g, "AUDIO IN", {255, 456, 92, 37}, 13, muted, true);
        g.setColour(line);
        g.fillRoundedRectangle(350, 472, 359, 6, 3);
        float fraction = jlimit(0.f, 1.f, (Decibels::gainToDecibels(level) + 60.f) / 60.f);
        g.setColour(level > 1 ? hues[0] : accent);
        g.fillRoundedRectangle(350, 472, 359 * fraction, 6, 3);
        label(g, level > silenceThreshold ? String(Decibels::gainToDecibels(level), 1) + " dBFS" : "Waiting for signal",
              {720, 456, 212, 37}, 15, muted, true, Justification::centredRight);
        label(g, "The print stays local until you choose Last bar or Full print. MIDI and takes stay intact.",
              {255, 501, 680, 30}, 16, ink);
        label(g, "Capture incoming audio only. Escape cancels.", {255, 605, 676, 26}, 14, muted);
    }
};
} // namespace afterbar
