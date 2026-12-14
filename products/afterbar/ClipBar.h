// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Kit.h"
#include "Recording.h"
#include "Zone.h"

namespace afterbar {
// The selected clip's row: where it comes from, how it is captured, its tempo, meter, bend range and voice.
class ClipBar final : public Zone {
  public:
    juce::TextButton load, arm;
    juce::TextEditor length, tempo, meter;
    juce::ComboBox input, bendRange;
    VoiceMenu voice;

    ClipBar(const Recording& capture, const Source& print) : recording(capture), printTarget(print) {
        button(load, "Import");
        menu(input, "Input", {"MIDI", "Audio", "MIDI x4"})
            .setTooltip("Multichannel MIDI uses the OUT assignments. Select Audio to capture one stem.");
        field(length, "Capture bars", "bars", 3, "0123456789");
        button(arm, "Arm");
        field(tempo, "Tempo", "BPM", 7, "0123456789.");
        field(meter, "Meter", "4/4", 5, "0123456789/");
        add(bendRange, "Bend range");
        for (int range = 1; range <= 96; ++range)
            if (validBendRange(range))
                bendRange.addItem(juce::String::fromUTF8("Bend  ±") + juce::String(range) + " st", range);
        bendRange.setTooltip("Match this part to the instrument pitch-bend range in semitones. Set before MIDI "
                             "import or recording. Changing it later rescales MIDI output.");
        add(voice, "Voice");
        addVoices(voice);
        voice.setTooltip("Polyphonic and Mono guide the voicing. A drum kit sets the keys MIDI out, clip drag and "
                         "export send.");
    }

  private:
    // Each control is as wide as what it holds, with room between them for the units drawn beside them.
    void layout() override {
        for (auto [c, x, w] : {std::tuple<juce::Component*, int, int>{&load, 226, 73},
                               {&input, 310, 87},
                               {&length, 404, 43},
                               {&arm, 485, 58},
                               {&tempo, 549, 56},
                               {&meter, 649, 47},
                               {&bendRange, 704, 116},
                               {&voice, 1011, 159}})
            place(*c, {x, 0, w, 28});
    }
    void draw(juce::Graphics& g) override {
        if (recording.active() && printTarget)
            label(g,
                  "Print audio   /   " + juce::String(recording.trace.bars) +
                      (recording.trace.bars == 1 ? " bar" : " bars"),
                  {310, 0, 167, 28}, 15, recording.colour(), true, juce::Justification::centred);
        else
            label(g, "bars", {452, 0, 32, 28}, 13, muted);
        label(g, "BPM", {610, 0, 36, 28}, 12, muted);
    }
    const Recording& recording;
    const Source& printTarget;
};
} // namespace afterbar
