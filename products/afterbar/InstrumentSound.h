// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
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

// The selected clip's sound, in one line along the roll's foot: what the clip has, its print and how much of it goes
// with the notes, Load audio and Print sound, and whether the previews play the prints. An audio file dropped on it
// pairs with the notes.
class InstrumentSound final : public juce::Component {
    using Button = juce::TextButton;
    using String = juce::String;
    Button options[3];
    Source current;
    int playhead = -1;
    static constexpr size_t bins = 174;
    static juce::Rectangle<int> waveArea() { return {136, 4, int(bins), 28}; }
    std::array<float, bins> peaks{};
    void add(Button& b, String id) {
        addAndMakeVisible(b);
        b.setComponentID(id);
        b.setName(id);
        b.setButtonText(id);
        b.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }
    void measure(const Clip& c) {
        peaks.fill(0);
        for (auto* ch : {&c.audio, &c.right})
            for (size_t i = 0; i < bins; ++i)
                for (size_t f = ch->size() * i / bins; f < ch->size() * (i + 1) / bins; ++f)
                    peaks[i] = std::max(peaks[i], std::abs((*ch)[f]));
    }

  public:
    enum class Use { none, main };

  private:
    Use use = Use::none;

  public:
    Button record, load, hear, remove, prints;
    std::function<void(SoundUse)> choose;
    bool dropping = false;
    InstrumentSound() {
        using namespace juce;
        add(hear, "Hear print");
        int i = 0;
        for (auto id : {"Local only", "Last bar", "Full print"}) {
            auto& b = options[i];
            add(b, id);
            b.onClick = [this, i] { choose(SoundUse(i)); };
            b.setColour(TextButton::buttonOnColourId, i ? accent : muted);
            ++i;
        }
        add(remove, "Remove");
        add(load, "Load audio");
        add(record, "Print sound");
        add(prints, "Use prints");
        prints.setToggleable(true);
        prints.setColour(TextButton::buttonOnColourId, panel);
        prints.setColour(TextButton::textColourOnId, accent);
        prints.setToggleState(true, dontSendNotification);
        record.setColour(TextButton::buttonColourId, accent);
        record.setColour(TextButton::textColourOffId, ground);
        record.setTooltip("Record the instrument playing this MIDI. You keep the notes and can undo the print.");
        load.setTooltip("Load a whole-bar audio file from your instrument, or drop it here.");
        remove.setTooltip("Detach this recording from this clip. Undo restores it.");
        hear.setTooltip("Audition the chosen excerpt. Local only plays the whole print.");
        options[0].setTooltip("Keep this recording in the project. Exclude it from generation.");
        options[1].setTooltip(
            "Include just the final bar with these notes when generating. Useful for drum tone and decay.");
        options[2].setTooltip("Include the entire recording with these notes when generating.");
    }
    // Whether a dropped audio file has notes to pair with.
    bool pairs() const { return bool(current); }
    // What the clip has, as the strip's first words say it.
    String state() const {
        if (!current)
            return {};
        if (dropping)
            return "Drop to pair";
        if (!current->sound)
            return "No sound";
        return current->use == SoundUse::local
                   ? String("Local only")
                   : String::fromUTF8("Print \u00b7 ") + (current->use == SoundUse::last ? "last bar" : "full");
    }
    void display(const Lane& lane, Use sent) {
        using namespace juce;
        auto next = lane.selected();
        if (!next || next->notes.empty())
            next.reset();
        if (next && next->sound && (!current || current->sound != next->sound))
            measure(*next->sound);
        current = next;
        use = sent;
        const bool printed = current && current->sound;
        for (auto* b : {&remove, &hear, &options[0], &options[1], &options[2]})
            b->setVisible(printed);
        record.setVisible(bool(current));
        load.setVisible(bool(current));
        record.setButtonText(printed ? "Reprint" : "Print sound");
        load.setButtonText(printed ? "Swap audio" : "Load audio");
        if (printed) {
            options[1].setEnabled(current->sound->bars > 1);
            for (int i = 0; i < 3; ++i)
                options[i].setToggleState(i == int(current->use), dontSendNotification);
        }
        const bool shared = printed && current->use != SoundUse::local;
        setDescription(!shared ? state()
                       : use == Use::none
                           ? state() + ", outside this request"
                           : String(current->use == SoundUse::last ? "Sending last bar" : "Sending full print"));
        resized();
        repaint();
    }
    void tick(int tick) {
        if (tick == playhead)
            return;
        playhead = tick;
        hear.setButtonText(tick >= 0 ? "Stop print" : "Hear print");
        hear.setToggleState(tick >= 0, juce::dontSendNotification);
        repaint(waveArea().expanded(2));
    }
    void resized() override {
        hear.setBounds(320, 4, 92, 28);
        for (int i = 0; i < 3; ++i)
            options[i].setBounds(420 + i * 84, 4, 82, 28);
        remove.setBounds(676, 4, 72, 28);
        // Load and Print keep to the right edge, beside the prints switch when it shows.
        int right = getWidth() - 4;
        for (auto [b, w] : {std::pair{&prints, 118}, {&record, 112}, {&load, 92}})
            if (b != &prints || prints.isVisible()) {
                b->setBounds(right - w, 4, w, 28);
                right -= w + 8;
            }
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        auto bg = getLocalBounds().toFloat();
        const bool included = use != Use::none;
        g.setColour(ground.interpolatedWith(accent, dropping ? .18f : .045f));
        g.fillRoundedRectangle(bg, 6);
        g.setColour(dropping ? accent : accent.withAlpha(included ? .56f : .16f));
        g.drawRoundedRectangle(bg.reduced(.6f), 6, 1.2f);
        if (!current)
            return;
        auto sound = current->sound;
        const bool sent = sound && included && current->use != SoundUse::local;
        label(g, state(), {14, 4, 116, 28}, 13, dropping || sent ? accent : sound ? ink : muted, true);
        if (!sound)
            return;
        int start = int(double(current->soundStart()) * bins / double(sound->audio.size()));
        const float mid = float(waveArea().getCentreY());
        for (int i = 0; i < int(bins); ++i) {
            g.setColour(i < start ? quiet.withAlpha(.4f) : sent ? accent : muted);
            float a = std::max(.6f, 12.f * std::sqrt(peaks[size_t(i)]));
            g.drawVerticalLine(waveArea().getX() + i, mid - a, mid + a);
        }
        if (playhead >= 0) {
            g.setColour(ink);
            g.fillRect(waveArea().getX() + int(double(playhead) * double(bins) / sound->ticks()), waveArea().getY(), 2,
                       waveArea().getHeight());
        }
    }
};
} // namespace afterbar
