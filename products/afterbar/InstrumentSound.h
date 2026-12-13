// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Roll.h"

namespace afterbar {
class ExportButton : public juce::TextButton {
  public:
    std::function<void()> drag;
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!dragged && e.getDistanceFromDragStart() > 5 && drag && isEnabled()) {
            dragged = true;
            drag();
        }
    }
    void mouseUp(const juce::MouseEvent& e) override {
        if (!dragged)
            TextButton::mouseUp(e);
        else
            setState(buttonNormal);
        dragged = false;
    }
    void mouseDown(const juce::MouseEvent& e) override {
        dragged = false;
        TextButton::mouseDown(e);
    }

  private:
    bool dragged = false;
};

class InstrumentSound final : public juce::Component {
    using Button = juce::TextButton;
    using String = juce::String;
    Button options[3];
    Source current;
    String title;
    bool drums = false;
    int playhead = -1;
    static constexpr int bins = 174;
    std::array<float, bins> peaks{};
    void add(Button& b, String id, int x, int width) {
        addAndMakeVisible(b);
        b.setComponentID(id);
        b.setName(id);
        b.setButtonText(id);
        b.setBounds(x, 8, width, 30);
        b.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void measure(const Clip& c) {
        peaks.fill(0);
        for (auto* ch : {&c.audio, &c.right})
            for (int i = 0; i < bins; ++i)
                for (size_t f = ch->size() * i / bins; f < ch->size() * (i + 1) / bins; ++f)
                    peaks[i] = std::max(peaks[i], std::abs((*ch)[f]));
    }

  public:
    enum class Use { none, main, extend };

  private:
    Use use = Use::none;

  public:
    Button record, load, hear, remove;
    std::function<void(SoundUse)> choose;
    bool dropping = false;
    InstrumentSound() {
        using namespace juce;
        add(record, "Print sound", 1010, 128);
        add(load, "Load WAV", 904, 100);
        add(hear, "Hear print", 409, 96);
        add(remove, "Remove", 822, 75);
        record.setColour(TextButton::buttonColourId, accent);
        record.setColour(TextButton::textColourOffId, ground);
        record.setTooltip("Record the instrument playing this MIDI. You keep the notes and can undo the print.");
        load.setTooltip("Load a whole-bar WAV from your instrument, or drop it here.");
        remove.setTooltip("Detach this recording from this clip. Undo restores it.");
        hear.setTooltip("Audition the chosen excerpt. Local only plays the whole print.");
        int i = 0;
        for (auto id : {"Local only", "Last bar", "Full print"}) {
            auto& b = options[i];
            add(b, id, 521 + 96 * i, 94);
            b.onClick = [this, i] { choose(SoundUse(i)); };
            b.setColour(TextButton::buttonOnColourId, i ? accent : muted);
            ++i;
        }
        options[0].setTooltip("Keep this recording in the project. Exclude it from generation.");
        options[1].setTooltip(
            "Include just the final bar with these notes when generating. Useful for drum tone and decay.");
        options[2].setTooltip("Include the entire recording with these notes when generating.");
    }
    void display(const Lane& lane, Use sent) {
        using namespace juce;
        auto next = lane.selected();
        if (!next || next->notes.empty()) {
            current.reset();
            return;
        }
        if (next->sound && (!current || current->sound != next->sound))
            measure(*next->sound);
        current = next;
        drums = lane.voice == Voice::drums;
        title = String(lane.name) + "   /   " + slotName(lane.pick);
        use = sent;
        bool printed = bool(current->sound);
        for (auto* b : {&remove, &hear, &options[0], &options[1], &options[2]})
            b->setVisible(printed);
        record.setButtonText(printed ? "Reprint" : "Print sound");
        load.setButtonText(printed ? "Swap WAV" : "Load WAV");
        if (printed) {
            options[1].setEnabled(current->sound->bars > 1);
            for (int i = 0; i < 3; ++i)
                options[i].setToggleState(i == int(current->use), dontSendNotification);
        }
        String state = !printed                          ? "MIDI only"
                       : current->use == SoundUse::local ? "Local only"
                       : use == Use::extend
                           ? current->use == SoundUse::last ? "Extend only, last bar" : "Extend only, full print"
                       : use == Use::main ? current->use == SoundUse::last ? "Sending last bar" : "Sending full print"
                                          : "Outside this request";
        setDescription(title + ". " + state);
        repaint();
    }
    void tick(int tick) {
        if (tick == playhead)
            return;
        playhead = tick;
        hear.setButtonText(tick >= 0 ? "Stop print" : "Hear print");
        hear.setToggleState(tick >= 0, juce::dontSendNotification);
        repaint(218, 0, bins + 6, 46);
    }
    void paint(juce::Graphics& g) override {
        if (!current)
            return;
        using namespace juce;
        auto bg = getLocalBounds().toFloat();
        auto sound = current->sound;
        const bool included = use != Use::none;
        g.setColour(ground.interpolatedWith(accent, dropping ? .18f : .045f));
        g.fillRoundedRectangle(bg, 6);
        g.setColour(dropping ? accent : accent.withAlpha(included ? .56f : .16f));
        g.drawRoundedRectangle(bg.reduced(.6f), 6, 1.2f);
        label(g, title, {14, 4, 194, 20}, 15, ink, true);
        String info = !sound                            ? "MIDI ONLY"
                      : current->use == SoundUse::local ? "PRINT   /   LOCAL ONLY"
                      : !included ? "OUTSIDE THIS REQUEST"
                                  : String(use == Use::extend ? "EXTEND ONLY   /   " : "REQUEST   /   ") +
                                        (current->use == SoundUse::last
                                             ? String("LAST BAR")
                                             : String(sound->bars) + (sound->bars == 1 ? " BAR" : " BARS"));
        label(g, info, {14, 23, 194, 18}, 12, included ? accent : muted, true);
        if (!sound) {
            label(g,
                  dropping ? "Drop the instrument WAV to pair it with these notes"
                  : drums  ? "MIDI gives the hits. Add your kit to capture attack, room and decay."
                           : "MIDI gives the notes. Add audio for tone, phrasing and dynamics.",
                  {220, 2, 664, 23}, 16, ink, true);
            label(g, "Drop a WAV here or print the instrument playing this clip. Your MIDI stays editable.",
                  {220, 22, 672, 21}, 14, muted);
            return;
        }
        int start = int(double(current->soundStart()) * bins / sound->audio.size());
        for (int i = 0; i < bins; ++i) {
            g.setColour(i < start ? quiet.withAlpha(.4f) : included ? accent : muted);
            float a = std::max(.6f, 15.f * std::sqrt(peaks[i]));
            g.drawVerticalLine(220 + i, 23 - a, 23 + a);
        }
        if (playhead >= 0) {
            g.setColour(ink);
            g.fillRect(220 + int(double(playhead) * bins / sound->ticks()), 5, 2, 36);
        }
    }
};
} // namespace afterbar
