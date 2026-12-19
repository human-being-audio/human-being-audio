// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Recording.h"

namespace afterbar {
enum class InputPath { audio, midi, file };

// One way in, drawn at any height: its mark, its name and whether it is the one chosen.
class InputChoice final : public juce::TextButton {
  public:
    InputPath path{};
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        using namespace juce;
        const float s = float(getHeight()) / 72.f;
        auto box = getLocalBounds().toFloat();
        bool selected = getToggleState();
        auto colour = selected ? accent : over ? ink : muted;
        auto bg = selected ? ground.interpolatedWith(accent, .12f) : paper;
        const float corner = std::max(4.f, 7 * s);
        g.setColour(bg.brighter(down ? .15f : over ? .07f : 0.f));
        g.fillRoundedRectangle(box, corner);
        g.setColour(hasKeyboardFocus(true) ? ink : selected ? accent : line);
        g.drawRoundedRectangle(box.reduced(.8f), corner, selected ? 1.6f : 1.f);
        {
            Graphics::ScopedSaveState mark(g);
            g.addTransform(AffineTransform::scale(s));
            g.setColour(colour);
            if (path == InputPath::audio) {
                constexpr float h[]{7, 17, 10, 28, 19, 9, 14, 6};
                int i = 0;
                for (float height : h)
                    g.fillRoundedRectangle(22.f + i++ * 4, 36 - height * .5f, 2.2f, height, 1.1f);
            } else if (path == InputPath::midi) {
                for (auto r : {Rectangle<float>{22, 43, 11, 4}, {30, 36, 12, 4}, {39, 29, 13, 4}, {45, 43, 7, 4}})
                    g.fillRoundedRectangle(r, 1);
            } else {
                Path folder;
                folder.startNewSubPath(23, 26);
                folder.lineTo(34, 26);
                folder.lineTo(38, 30);
                folder.lineTo(51, 30);
                folder.lineTo(51, 47);
                folder.lineTo(23, 47);
                folder.closeSubPath();
                g.strokePath(folder, PathStrokeType(2, PathStrokeType::curved));
                g.drawLine(24, 34, 50, 34, 1.6f);
            }
        }
        const int text = int(72 * s);
        label(g, getButtonText(), {text, 0, getWidth() - text - int(38 * s), getHeight()}, std::max(15.f, 20 * s),
              selected ? accent : ink, true);
        const float radio = 14 * s, x = getWidth() - 36 * s, y = (getHeight() - radio) * .5f;
        g.setColour(selected ? accent : quiet);
        g.drawEllipse(x, y, radio, radio, 1.25f);
        if (selected)
            g.fillEllipse(x + radio / 4, y + radio / 4, radio / 2, radio / 2);
    }
};

// The three ways music gets in: record audio, record MIDI or import a file, with how many bars a recording takes and,
// in the app, its click and count-in. The first screen holds one and an empty source or landing cell another, and both
// hand what is chosen to the same arming and import.
class WaysIn {
  public:
    InputPath path = InputPath::audio;
    InputChoice choices[3];
    juce::ComboBox length, click, lead;
    juce::TextButton primary;
    // changed: a way or a length was chosen. go: the primary button was pressed.
    std::function<void()> changed, go;

    explicit WaysIn(const juce::String& armId) {
        using namespace juce;
        int i = 0;
        for (auto text : {"Record audio", "Record MIDI", "Import file"}) {
            auto& b = choices[i];
            b.path = InputPath(i);
            name(b, text).setButtonText(text);
            b.setMouseCursor(MouseCursor::PointingHandCursor);
            b.setRadioGroupId(1, dontSendNotification);
            b.onClick = [this, i] {
                path = InputPath(i);
                if (changed)
                    changed();
            };
            ++i;
        }
        name(length, "Length");
        for (int bars : {1, 2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128})
            length.addItem(count(bars), bars);
        length.setSelectedId(4, dontSendNotification);
        // Any whole number of bars up to 128 can be typed where the list does not have it.
        length.setEditableText(true);
        length.setTooltip("Bars to record. Choose one or type any number from 1 to 128.");
        length.onChange = [this] {
            if (changed)
                changed();
        };
        name(primary, armId).setButtonText("Arm 4 bars");
        primary.setMouseCursor(MouseCursor::PointingHandCursor);
        primary.setColour(TextButton::buttonColourId, accent);
        primary.setColour(TextButton::textColourOffId, ground);
        primary.onClick = [this] {
            if (go)
                go();
        };
        name(click, "Click").addItemList({"Click off", "Count only", "Soft click", "Click on"}, 1);
        click.setTooltip("Metronome for the count-in, recording, preview and MIDI out. Count only goes quiet when "
                         "recording starts. Use headphones with a mic.");
        name(lead, "Count-in").addItemList({"Start now", "Count 1 bar", "Count 2 bars"}, 1);
        lead.setTooltip("Wait this many bars after Arm. Start now skips the count-in. Choose Click off for a silent "
                        "count.");
    }
    // The click and the count-in belong to the app alone: in a DAW the host's metronome counts.
    void attach(juce::Component& parent, bool app) {
        for (auto& b : choices)
            parent.addAndMakeVisible(b);
        parent.addAndMakeVisible(length);
        parent.addAndMakeVisible(primary);
        if (app) {
            parent.addChildComponent(click);
            parent.addChildComponent(lead);
        }
    }
    // The typed or chosen length, or 0 when it is not a number of bars a recording can take.
    int bars() const {
        const int n = length.getText().getIntValue();
        return n >= 1 && n <= 128 ? n : 0;
    }
    void setBars(int n) {
        if (length.indexOfItemId(n) >= 0)
            length.setSelectedId(n, juce::dontSendNotification);
        else
            length.setText(juce::String(n), juce::dontSendNotification);
    }
    void show(const Recording& recording, bool enabled) {
        for (auto& b : choices)
            b.setToggleState(b.path == path, juce::dontSendNotification);
        recording.button(primary, false);
        if (path == InputPath::file)
            primary.setTooltip("Import MIDI or a whole-bar audio file.");
        if (!recording.active())
            primary.setButtonText(path == InputPath::file ? juce::String("Choose file")
                                  : bars()                ? "Arm " + count(bars())
                                                          : juce::String("Type 1 to 128 bars"));
        primary.setEnabled(enabled && (path == InputPath::file || bars() || recording.active()));
    }
    static juce::String count(int bars) { return juce::String(bars) + (bars == 1 ? " bar" : " bars"); }

  private:
    template <class C> static C& name(C& c, const juce::String& id) {
        c.setName(id);
        c.setComponentID(id);
        return c;
    }
};

// An empty source or landing cell's ways in, beside the cell: a recording fills the cell, and so does a file.
class CellWaysIn final : public juce::Component {
    bool app = false;
    int parts = 1;

  public:
    WaysIn ways{"Arm"};
    // Several parts can be recorded at once, each from the MIDI channel it sends on.
    juce::ComboBox input;

    explicit CellWaysIn(bool standalone) : app(standalone) {
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        setTitle("Ways in");
        ways.attach(*this, app);
        input.setName("Input");
        input.setComponentID("Input");
        input.addItem("This part", 1);
        input.addItem("All parts", 2);
        input.setSelectedId(1, juce::dontSendNotification);
        input.setTooltip("All parts records each part from the MIDI channel it sends on.");
        addChildComponent(input);
        layOut();
    }
    bool many() const { return ways.path == InputPath::midi && input.isVisible() && input.getSelectedId() == 2; }
    void show(const Recording& recording, int count) {
        parts = count;
        input.changeItemText(2, "All " + juce::String(count) + " parts");
        if (count < 2)
            input.setSelectedId(1, juce::dontSendNotification);
        ways.show(recording, true);
        layOut();
    }

  private:
    void layOut() {
        constexpr int w = 268, row = 30, gap = 6;
        int y = 0;
        for (auto& b : ways.choices) {
            b.setBounds(0, y, w, 36);
            y += 36 + 4;
        }
        y += gap;
        const bool record = ways.path != InputPath::file;
        ways.length.setVisible(record);
        input.setVisible(ways.path == InputPath::midi && parts > 1);
        if (record) {
            ways.length.setBounds(0, y, input.isVisible() ? 108 : w, row);
            input.setBounds(114, y, w - 114, row);
            y += row + gap;
        }
        if (app) {
            ways.click.setVisible(record);
            ways.lead.setVisible(record);
            if (record) {
                ways.click.setBounds(0, y, (w - gap) / 2, row);
                ways.lead.setBounds((w + gap) / 2, y, (w - gap) / 2, row);
                y += row + gap;
            }
        }
        ways.primary.setBounds(0, y, w, 34);
        setSize(w, y + 34);
    }
};
} // namespace afterbar
