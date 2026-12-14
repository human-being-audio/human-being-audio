// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "InstrumentSound.h"
#include "Kit.h"
#include "Zone.h"

namespace afterbar {
// One of the selected clip's own commands. Its line and its cell's menu are built from the same list.
struct ClipCommand {
    juce::String menuText;
    bool enabled = false;
    std::function<void()> run;
};

// What plays and where it is: Play with what it plays, the bar counter, and under them the selected clip's line: its
// name, what it is, the kit it plays and its commands.
class Transport final : public Zone {
  public:
    KitLink kitLink;
    juce::TextButton checkKeys, play, scopes[4], rewind, loop;
    juce::TextButton takeLeft, takeRight, promote, join, clear;
    juce::TextEditor title;
    ExportButton exportMidi;
    // Only the standalone app has its own click: in a DAW the host's metronome counts.
    juce::ComboBox click, lead;

    Transport(const Song& song, const Roll& pianoRoll, bool app) : view(song), roll(pianoRoll), standalone(app) {
        button(play, "Play").setTooltip("Play or stop what the scope beside it names.");
        int i = 0;
        for (auto [name, tip] : {std::pair{"Clip", "The selected clip, with a guide sound or its own recording."},
                                 {"Chain", "The selected take with the clips it follows and its landing."},
                                 {"Mix", "The selected clips of every audible part together."},
                                 {"Song", "Every audible part's chain, in order, with the landings."}}) {
            auto& b = button(scopes[i++], name);
            b.setTooltip(juce::String(tip) + " Changing it while playing keeps the position.");
            b.setDescription("What Play plays and Loop repeats");
            b.setRadioGroupId(1);
            b.setToggleable(true);
            b.setColour(juce::TextButton::buttonOnColourId, panel);
            b.setColour(juce::TextButton::textColourOnId, accent);
        }
        button(rewind, "Rewind").setTooltip("Play from the start. Click the bar ruler to start anywhere.");
        button(loop, "Loop").setClickingTogglesState(true);
        loop.setTooltip("Repeat what the scope plays.");
        button(takeLeft, "Previous take").setButtonText("<");
        takeLeft.setTooltip("Previous take   [     Keeps the current playback position.");
        field(title, "Name", "Name", 30);
        button(takeRight, "Next take").setButtonText(">");
        takeRight.setTooltip("Next take   ]     Keeps the current playback position.");
        add(kitLink, "Kit").setMouseCursor(juce::MouseCursor::PointingHandCursor);
        button(checkKeys, "Check keys");
        checkKeys.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffff907c).withAlpha(.14f));
        checkKeys.setColour(juce::TextButton::textColourOffId, juce::Colour(0xffffa190));
        checkKeys.setTooltip("A hit in this clip has no key, or two hits share one. Open Custom keys to fix it.");
        button(promote, "Use as A").setTooltip("Copy this clip into A, the source Continue and Bridge start from.");
        button(join, "Join").setTooltip("Write the chain this take ends, and its landing, as one take.");
        button(clear, "Clear").setTooltip("Remove this clip. Undo restores it.");
        button(exportMidi, "Export").setButtonText("Drag MIDI");
        exportMidi.setColour(juce::TextButton::textColourOffId, accent);
        playing(false);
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
        const int x = captionX +
                      std::min(juce::GlyphArrangement::getStringWidthInt(font(14, true), caption()),
                               commandsX - 12 - captionX - separator() - link - more) +
                      separator();
        kitArea = {x, 45, link, 28};
        keysArea.setPosition(x + link + 6, 45);
        place(kitLink, kitArea);
        place(checkKeys, keysArea);
        checkKeys.setVisible(check);
    }
    // The clip's commands as its line shows them: Use as A, Join, Clear, then the MIDI drag that saves when clicked.
    void offer(const std::vector<ClipCommand>& commands) {
        auto buttons = std::array<juce::Button*, 4>{&promote, &join, &clear, &exportMidi};
        for (size_t i = 0; i < buttons.size(); ++i)
            buttons[i]->setEnabled(commands.at(i).enabled);
    }
    // The same commands as the menu a filled cell opens.
    static juce::PopupMenu commandMenu(const std::vector<ClipCommand>& commands) {
        juce::PopupMenu m;
        for (const auto& command : commands)
            m.addItem(command.menuText, command.enabled, false, command.run);
        return m;
    }
    // What Play plays now, and whether it is playing, so its colours follow.
    void playing(bool on) {
        play.setButtonText(on ? "Stop" : "Play");
        play.setColour(juce::TextButton::buttonColourId, on ? accent : paper);
        play.setColour(juce::TextButton::textColourOffId, on ? ground : accent);
    }

  private:
    static constexpr int captionX = 246, commandsX = 868;
    void layout() override {
        place(play, {22, 9, 76, 28});
        for (int i = 0; i < 4; ++i)
            place(scopes[i], {104 + i * 60, 9, 58, 28});
        place(rewind, {352, 9, 70, 28});
        place(loop, {426, 9, 56, 28});
        place(takeLeft, {22, 45, 26, 28});
        place(title, {52, 45, 160, 28});
        place(takeRight, {216, 45, 26, 28});
        place(kitLink, kitArea);
        place(checkKeys, keysArea);
        juce::FlexBox commands;
        commands.justifyContent = juce::FlexBox::JustifyContent::flexEnd;
        for (auto [c, w] :
             {std::pair<juce::Component*, int>{&promote, 80}, {&join, 52}, {&clear, 56}, {&exportMidi, 88}})
            commands.items.add(juce::FlexItem(*c).withWidth(float(w)).withHeight(28).withMargin({0, 0, 0, 6}));
        commands.performLayout(at({commandsX, 45, 1170 - commandsX, 28}));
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
        if (playing) {
            juce::StringArray now;
            for (int i = 0; i < view.count(); ++i)
                if (auto* seg = roll.playing(i))
                    now.add(juce::String(view.lanes[size_t(i)].name) + " " + slotName(seg->slot));
            const int left = (standalone ? leadArea().getRight() : timeBox.getRight()) + 14;
            label(g,
                  now.isEmpty()    ? juce::String("Rest")
                  : now.size() > 3 ? juce::String(now.size()) + " parts"
                                   : now.joinIntoString("  +  "),
                  {left, 9, 1170 - left, 28}, 13, ink, true, juce::Justification::centredRight);
        }
        const int captionEnd = kitLink.isVisible() ? kitLink.getX() - separator() : commandsX - 12;
        label(g, caption(), {captionX, 42, captionEnd - captionX, 34}, 14, hues[view.focus], true);
        if (kitLink.isVisible())
            label(g, "/", {captionEnd, 42, separator(), 34}, 14, hues[view.focus], true, juce::Justification::centred);
    }
    const Song& view;
    const Roll& roll;
    const bool standalone;
    juce::Rectangle<int> kitArea{375, 45, 201, 28}, keysArea{580, 45, 96, 28};

    static int separator() { return juce::GlyphArrangement::getStringWidthInt(font(14, true), "   /   "); }
    // The part and slot the name field's clip sits in, and what it holds. The take's own name is in the field.
    juce::String caption() const {
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[size_t(lane.pick - 2)] : nullptr;
        juce::String text = juce::String(lane.name) + "   /   " + slotName(lane.pick);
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
