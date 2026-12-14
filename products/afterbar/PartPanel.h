// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Kit.h"

namespace afterbar {
// The focused part's own settings, opened from its name: what it is called, its voicing or the kit that plays it, the
// MIDI channel it sends on, its bend range, the part it arpeggiates, and removing it. Each change is one undo step.
class PartPanel final : public juce::Component {
    using String = juce::String;
    int part = -1;
    bool confirming = false;
    String named;

  public:
    juce::TextEditor name;
    VoiceMenu voice;
    juce::ComboBox channel, bend, arp;
    juce::TextButton remove;
    // renamed: a part was given a new name. removing: removal was confirmed. finished: Return or Escape left the name.
    std::function<void(int, String)> renamed;
    std::function<void()> removing, finished;

    PartPanel() {
        using namespace juce;
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        add(name, "Part name");
        name.setFont(font(15));
        name.setIndents(8, 7);
        name.setInputRestrictions(24);
        name.setSelectAllWhenFocused(true);
        name.setTextToShowWhenEmpty("Name this part", quiet);
        name.onReturnKey = [this] {
            commit();
            if (finished)
                finished();
        };
        name.onEscapeKey = [this] {
            name.setText(named, false);
            if (finished)
                finished();
        };
        name.onFocusLost = [this] { commit(); };
        add(voice, "Voice");
        addVoices(voice);
        voice.setTooltip("Polyphonic and Mono guide the voicing. A drum kit sets the keys MIDI out, clip drag and "
                         "export send.");
        add(channel, "Channel");
        for (int i = 1; i <= 16; ++i)
            channel.addItem("Channel " + String(i), i);
        channel.setTooltip("MIDI channel for MIDI out and export. Choose distinct channels for a band file.");
        add(bend, "Bend range");
        for (int range = 1; range <= 96; ++range)
            if (validBendRange(range))
                bend.addItem(String::fromUTF8("Bend  ±") + String(range) + " st", range);
        bend.setTooltip("Match this part to the instrument pitch-bend range in semitones. Set before MIDI import or "
                        "recording. Changing it later rescales MIDI output.");
        add(arp, "Arpeggiate");
        arp.setTooltip("Arpeggiate the chords another part plays. A following part is voiced Mono.");
        add(remove, "Remove part").setButtonText("Remove part");
        remove.setMouseCursor(MouseCursor::PointingHandCursor);
        remove.setColour(TextButton::textColourOffId, hues[0]);
        remove.onClick = [this] {
            if (!confirming) {
                confirming = true;
                remove.setButtonText("Confirm removal");
                remove.setTooltip("Removes this part and all its takes. Undo restores them.");
                return;
            }
            confirming = false;
            if (removing)
                removing();
        };
    }
    // Shows the focused part, keeping a name being typed and a removal being confirmed while it stays the same part.
    void show(const Song& song) {
        using namespace juce;
        const auto& lane = song.lane();
        const bool same = std::exchange(part, song.focus) == song.focus;
        if (!same)
            confirming = false;
        named = String(lane.name);
        if (!same || !name.hasKeyboardFocus(false))
            name.setText(named, false);
        setTitle(named + " settings");
        // What analysis heard in the part, for the name's hover and a screen reader.
        setDescription(String(lane.character));
        name.setTooltip(String(lane.character));
        voice.setSelectedId(voiceItem(lane), dontSendNotification);
        channel.setSelectedId(lane.channel, dontSendNotification);
        bend.setSelectedId(lane.bendRange, dontSendNotification);
        bend.setColour(ComboBox::outlineColourId,
                       lane.selected() && !lane.selected()->bends.empty() ? hues[song.focus] : line);
        arp.clear(dontSendNotification);
        arp.addItem("No arpeggio", 1);
        for (int i = 0; i < song.count(); ++i)
            if (i != song.focus)
                arp.addItem("Follow " + String(song.lanes[size_t(i)].name), i + 2);
        arp.setSelectedId(lane.arpSource + 2, dontSendNotification);
        remove.setVisible(song.count() > 1);
        if (!confirming) {
            remove.setButtonText("Remove part");
            remove.setTooltip("Remove this part and all its takes");
        }
        layOut();
    }
    void reset() { confirming = false; }
    // The name is the part's once Return is pressed or the field is left, whichever way the panel closes.
    void commit() {
        const auto text = name.getText().trim();
        if (text.isEmpty())
            name.setText(named, false);
        else if (text != named && renamed && part >= 0) {
            named = text;
            renamed(part, text);
        }
    }

  private:
    template <class C> C& add(C& c, const String& id) {
        c.setName(id);
        c.setComponentID(id);
        addAndMakeVisible(c);
        return c;
    }
    void layOut() {
        constexpr int w = 248, row = 28, gap = 6;
        name.setBounds(0, 0, w, 30);
        voice.setBounds(0, 36, w, row);
        channel.setBounds(0, 70, (w - gap) / 2, row);
        bend.setBounds((w + gap) / 2, 70, (w - gap) / 2, row);
        arp.setBounds(0, 104, w, row);
        remove.setBounds(0, 144, w, row);
        setSize(w, remove.isVisible() ? remove.getBottom() : arp.getBottom());
    }
};
} // namespace afterbar
