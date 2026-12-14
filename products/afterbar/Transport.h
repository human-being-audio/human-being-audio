// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "InstrumentSound.h"
#include "Kit.h"
#include "Zone.h"

namespace afterbar {
// What plays and where it is: the listening buttons, the bar counter and the MIDI drags, and under them the line
// that names the clip being edited and what is playing now.
class Transport final : public Zone {
  public:
    KitLink kitLink;
    juce::TextButton checkKeys, rewind, loop, play, context, mix, songPlay, prints;
    ExportButton exportMidi, bandMidiButton;
    // Only the standalone app has its own click: in a DAW the host's metronome counts.
    juce::ComboBox click, lead;

    Transport(const Song& song, const Roll& pianoRoll, const Listen& heard, bool app)
        : view(song), roll(pianoRoll), listening(heard), standalone(app) {
        add(kitLink, "Kit").setMouseCursor(juce::MouseCursor::PointingHandCursor);
        button(checkKeys, "Check keys");
        checkKeys.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffff907c).withAlpha(.14f));
        checkKeys.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffffa190));
        checkKeys.setTooltip("A hit in this clip has no key, or two hits share one. Open Custom keys to fix it.");
        button(rewind, "Rewind").setTooltip("Play from the start of this view. Click the bar ruler to start anywhere.");
        button(loop, "Loop").setClickingTogglesState(true);
        loop.setTooltip("Repeat this whole preview, including any source and landing.");
        button(play, "Play clip").setTooltip("Hear the MIDI with a guide sound, or listen to a selected recording.");
        button(context, "Play context");
        button(mix, "Play mix")
            .setTooltip(
                "Hear the selected clips together. Switch between full-length prints and guide sounds above the roll.");
        button(songPlay, "Play song")
            .setTooltip(
                "Play A, the selected takes and the bridge landing for all audible lanes. Short parts leave space.");
        button(prints, "Use prints").setToggleState(true, juce::dontSendNotification);
        prints.setToggleable(true);
        button(exportMidi, "Export").setButtonText("Drag clip MIDI");
        button(bandMidiButton, "Band MIDI").setButtonText("Drag all MIDI");
        for (auto* b : {&exportMidi, &bandMidiButton}) {
            b->setTooltip("Drag into a DAW or click to save a MIDI file.");
            b->setColour(juce::TextButton::textColourOffId, accent);
        }
        for (auto* b : {&play, &mix, &context, &songPlay}) {
            b->setColour(juce::TextButton::buttonOnColourId, panel);
            b->setColour(juce::TextButton::textColourOnId, accent);
        }
        if (!standalone)
            return;
        menu(click, "Click", {"Click off", "Count only", "Soft click", "Click on"})
            .setTooltip("Metronome for the count-in, recording, preview and MIDI out. Count only goes quiet when "
                        "recording starts. Use headphones with a mic.");
        menu(lead, "Count-in", {"Start now", "Count 1 bar", "Count 2 bars"})
            .setTooltip("Wait this many bars after Arm. Start now skips the count-in. Choose Click off for a silent "
                        "count.");
    }
    // The bar counter, where the playing position is drawn and, while recording, the time left.
    juce::Rectangle<int> counter() const {
        return standalone ? juce::Rectangle{494, 7, 207, 32} : juce::Rectangle{588, 7, 281, 32};
    }
    // Where the click and the count-in sit when they are in this row.
    static juce::Rectangle<int> clickArea() { return {711, 9, 110, 28}; }
    static juce::Rectangle<int> leadArea() { return {826, 9, 104, 28}; }
    // The kit follows the caption it completes, and Check keys follows the kit when a hit has no key.
    void placeKit(bool check) {
        const int link = kitLink.bestWidth(), more = check ? checkKeys.getWidth() + 6 : 0;
        const int x = 87 +
                      std::min(juce::GlyphArrangement::getStringWidthInt(font(14, true), caption()),
                               589 - 87 - separator() - link - more) +
                      separator();
        kitArea = {x, 45, link, 28};
        keysArea.setPosition(x + link + 6, 45);
        place(kitLink, kitArea);
        place(checkKeys, keysArea);
        checkKeys.setVisible(check);
    }

  private:
    void layout() override {
        // The listening buttons run from the left edge to the counter, with the rewind and loop pair set apart.
        juce::FlexBox listen;
        listen.alignItems = juce::FlexBox::AlignItems::flexStart;
        for (auto [c, w, gap] : {std::tuple<juce::Component*, int, int>{&play, standalone ? 72 : 90, 0},
                                 {&context, standalone ? 99 : 119, 4},
                                 {&mix, standalone ? 70 : 85, 4},
                                 {&songPlay, standalone ? 80 : 92, 4},
                                 {&rewind, standalone ? 65 : 78, standalone ? 8 : 10},
                                 {&loop, standalone ? 52 : 61, 4}})
            listen.items.add(juce::FlexItem(*c).withWidth(float(w)).withHeight(28).withMargin({0, 0, 0, float(gap)}));
        listen.performLayout(at({22, 9, counter().getX() - 22, 28}));
        juce::FlexBox drags;
        drags.justifyContent = juce::FlexBox::JustifyContent::flexEnd;
        drags.alignItems = juce::FlexBox::AlignItems::flexStart;
        drags.items.add(juce::FlexItem(exportMidi).withWidth(standalone ? 112.f : 139.f).withHeight(28));
        drags.items.add(juce::FlexItem(bandMidiButton)
                            .withWidth(standalone ? 112.f : 143.f)
                            .withHeight(28)
                            .withMargin({0, 0, 0, 5}));
        drags.performLayout(at({counter().getRight(), 9, 1170 - counter().getRight(), 28}));
        place(kitLink, kitArea);
        place(checkKeys, keysArea);
        place(prints, {1037, 45, 133, 28});
    }
    void draw(juce::Graphics& g) override {
        const bool playing = roll.playhead >= 0;
        auto& path = roll.sections();
        auto grid = path.empty() ? view.grid : path.front().clip->grid;
        int beat = grid.ticks() / grid.numerator;
        int tick = std::max(0, roll.playhead);
        auto digits = [](int value, int width = 2) { return juce::String(value).paddedLeft('0', width); };
        auto position = digits(1 + tick / grid.ticks()) + " . " + digits(1 + tick % grid.ticks() / beat) + " . " +
                        digits(tick % beat, 3);
        g.setColour(paper);
        auto timeBox = counter();
        g.fillRoundedRectangle(timeBox.toFloat(), 4);
        int x = timeBox.getX() + 12;
        g.setColour(playing ? accent : quiet);
        if (playing) {
            juce::Path arrow;
            arrow.addTriangle(float(x), 17, float(x), 29, float(x + 9), 23);
            g.fillPath(arrow);
        } else
            g.fillRect(x, 19, 8, 8);
        label(g, position, {x + 18, 7, 126, 32}, standalone ? 16 : 18, playing ? accent : ink, true);
        label(g,
              path.empty()
                  ? "NO CLIP"
                  : juce::String(roll.ticks() / grid.ticks()) + (roll.ticks() == grid.ticks() ? " BAR" : " BARS"),
              timeBox.withTrimmedRight(10).removeFromRight(65), 12, muted, true, juce::Justification::centredRight);
        const auto& lane = view.lane();
        const auto hue = hues[view.focus];
        label(g, "EDITING", {22, 42, 62, 34}, 11, muted, true);
        const int captionEnd = kitLink.isVisible() ? kitLink.getX() - separator() : 589;
        label(g, caption(), {87, 42, captionEnd - 87, 34}, 14, hue, true);
        if (kitLink.isVisible())
            label(g, "/", {captionEnd, 42, separator(), 34}, 14, hue, true, juce::Justification::centred);
        auto scope = juce::StringArray{"Clip", "Context", "Mix", "Song"}[int(listening)];
        juce::StringArray now;
        for (int i = 0; i < view.count(); ++i)
            if (auto* seg = roll.playing(i))
                now.add(juce::String(view.lanes[i].name) + " " + slotName(seg->slot));
        label(g, playing ? "PLAYING" : "PREVIEW", {597, 42, 65, 34}, 11, playing ? accent : muted, true);
        label(g,
              scope + "   /   " +
                  (playing ? (now.isEmpty() ? "Rest"
                              : now.size() > 4
                                  ? juce::String(now.size()) + " parts   /   " +
                                        (roll.playing(view.focus)
                                             ? juce::String(lane.name) + " " + slotName(roll.playing(view.focus)->slot)
                                             : "Focused part resting")
                                  : now.joinIntoString("   +   "))
                           : (path.empty() ? juce::String("Choose a clip to listen")
                                           : juce::String("Click the ruler to play from any beat"))),
              {664, 42, prints.isVisible() ? 365 : 506, 34}, 13, playing ? ink : muted, playing);
    }
    const Song& view;
    const Roll& roll;
    const Listen& listening;
    const bool standalone;
    juce::Rectangle<int> kitArea{375, 45, 201, 28}, keysArea{580, 45, 96, 28};

    static int separator() { return juce::GlyphArrangement::getStringWidthInt(font(14, true), "   /   "); }
    juce::String caption() const {
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[lane.pick - 2] : nullptr;
        juce::String text = juce::String(lane.name) + "   /   " + slotName(lane.pick);
        if (take)
            text += "   /   " + juce::String(take->name);
        if (c)
            text += "   /   " + (c->notes.empty() ? juce::String(c->right.empty() ? "Mono audio" : "Stereo audio")
                                                  : noteCount(c->notes.size()));
        if (c && !c->bends.empty())
            text += juce::String::fromUTF8("   /   Bend ±") + juce::String(lane.bendRange) + " st";
        if (take && take->dollars > 0)
            text += "   /   " + dollars(take->dollars);
        return text;
    }
};
} // namespace afterbar
