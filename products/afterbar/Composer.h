// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Compose.h"
#include "Lineage.h"
#include "Tick.h"
#include "Zone.h"

namespace afterbar {
// A word of the request that is also a control: the colour of the part the request writes, on a faint ground of
// it, with a mark when it opens a list.
struct Word {
    static constexpr int pad = 8, mark = 9;
    static juce::Font type() { return font(16, true); }
    static int width(const juce::String& text, bool opens) {
        return juce::GlyphArrangement::getStringWidthInt(type(), text) + 2 * pad + (opens ? pad + mark : 0);
    }
    static void paint(juce::Graphics& g, juce::Component& c, const juce::String& text, juce::Colour hue, bool opens,
                      bool over, bool down) {
        const auto area = c.getLocalBounds().toFloat();
        const float alpha = c.isEnabled() ? 1.f : .45f;
        g.setColour(hue.withAlpha((down ? .26f : over ? .2f : .13f) * alpha));
        g.fillRoundedRectangle(area, 4);
        if (c.hasKeyboardFocus(true)) {
            g.setColour(hue);
            g.drawRoundedRectangle(area.reduced(.5f), 4, 1);
        }
        auto box = c.getLocalBounds().reduced(pad, 0);
        g.setColour(hue.withMultipliedAlpha(alpha));
        if (opens) {
            const auto place = box.removeFromRight(mark).toFloat();
            juce::Path v;
            const float x = place.getCentreX(), y = place.getCentreY();
            v.startNewSubPath(x - 4, y - 2);
            v.lineTo(x, y + 2);
            v.lineTo(x + 4, y - 2);
            g.strokePath(v, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            box.removeFromRight(pad);
        }
        g.setFont(type());
        g.drawText(text, box, juce::Justification::centredLeft, false);
    }
};

// A word chosen from a list: the part the request writes, or the clip it starts from.
class Choice final : public juce::ComboBox {
  public:
    juce::Colour hue = accent;
    // What the grid says of an item, set beside it in the list.
    std::function<juce::String(int id)> tag;

    Choice() {
        setColour(textColourId, juce::Colours::transparentBlack);
        setMouseClickGrabsKeyboardFocus(false);
    }
    juce::String shown() const { return getSelectedId() ? getText() : getTextWhenNothingSelected(); }
    int bestWidth() const { return Word::width(shown(), true); }
    void paint(juce::Graphics& g) override { Word::paint(g, *this, shown(), hue, true, isMouseOver(true), false); }
    void mouseEnter(const juce::MouseEvent& e) override {
        ComboBox::mouseEnter(e);
        repaint();
    }
    void mouseExit(const juce::MouseEvent& e) override {
        ComboBox::mouseExit(e);
        repaint();
    }
    void showPopup() override {
        if (!isEnabled())
            return;
        auto menu = *getRootMenu();
        const int selected = getSelectedId();
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
            if (auto& item = it.getItem(); item.itemID != 0) {
                item.isTicked = item.itemID == selected;
                if (tag)
                    item.shortcutKeyDescription = tag(item.itemID);
            }
        menu.setLookAndFeel(&getLookAndFeel());
        menu.showMenuAsync(juce::PopupMenu::Options()
                               .withTargetComponent(this)
                               .withItemThatMustBeVisible(selected)
                               .withInitiallySelectedItem(selected)
                               .withMinimumWidth(getWidth())
                               .withMaximumNumColumns(1)
                               .withStandardItemHeight(26),
                           [safe = SafePointer<Choice>(this)](int result) {
                               if (!safe)
                                   return;
                               safe->hidePopup();
                               if (result > 0)
                                   safe->setSelectedId(result);
                           });
    }
};

// A word that runs a command.
class Command final : public juce::TextButton {
  public:
    juce::Colour hue = accent;
    Command() { setMouseClickGrabsKeyboardFocus(false); }
    int bestWidth() const { return Word::width(getButtonText(), false); }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        Word::paint(g, *this, getButtonText(), hue, false, over, down);
    }
};

// The request as one line: its words drawn as text, and its controls standing where their words fall. A screen reader
// reads the whole line as the group's title, then each control in it.
class Sentence final : public juce::Component {
  public:
    struct Piece {
        juce::String text;
        juce::Component* control = nullptr;
        bool strong = false;
        juce::Rectangle<int> area{};
    };
    static constexpr int gap = 5, number = 44;
    juce::Colour hue = accent;

    Sentence() { setInterceptsMouseClicks(false, true); }
    void say(std::vector<Piece> next) {
        pieces = std::move(next);
        juce::StringArray words;
        for (auto& p : pieces)
            words.add(p.text);
        setTitle(words.joinIntoString(" "));
        for (auto* child : getChildren())
            child->setVisible(std::any_of(pieces.begin(), pieces.end(), [&](auto& p) { return p.control == child; }));
        resized();
        repaint();
    }
    void resized() override {
        int x = 0;
        for (auto& p : pieces) {
            int w = number;
            if (auto* choice = dynamic_cast<Choice*>(p.control))
                w = choice->bestWidth();
            else if (auto* command = dynamic_cast<Command*>(p.control))
                w = command->bestWidth();
            else if (!p.control)
                w = juce::GlyphArrangement::getStringWidthInt(font(16, p.strong), p.text) + 1;
            if (p.control)
                p.control->setBounds(x, 0, w, getHeight());
            p.area = {x, 0, w, getHeight()};
            x += w + gap;
        }
    }
    void paint(juce::Graphics& g) override {
        for (auto& p : pieces)
            if (!p.control)
                label(g, p.text, p.area, 16, ink, p.strong);
            else if (dynamic_cast<juce::TextEditor*>(p.control)) {
                // A typed word is drawn as the chosen ones are; the field itself draws only its text.
                const auto area = p.area.toFloat();
                g.setColour(hue.withAlpha(isEnabled() ? .13f : .06f));
                g.fillRoundedRectangle(area, 4);
                if (p.control->hasKeyboardFocus(true)) {
                    g.setColour(hue);
                    g.drawRoundedRectangle(area.reduced(.5f), 4, 1);
                }
            }
    }

  private:
    std::vector<Piece> pieces;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }
};

// What to write next and what it costs: the local arp, the modes, the request said as a sentence whose words are its
// controls, the brief, and the buttons that send it.
class Composer final : public Zone {
  public:
    // A mode that cannot run on the selection says what it needs while it has keyboard focus, as the mouse's tooltip
    // does.
    class ModeButton final : public juce::TextButton {
        void focusGained(FocusChangeType cause) override {
            TextButton::focusGained(cause);
            if (auto* zone = getParentComponent())
                zone->repaint();
        }
        void focusLost(FocusChangeType cause) override {
            TextButton::focusLost(cause);
            if (auto* zone = getParentComponent())
                zone->repaint();
        }
    };
    juce::ComboBox division, reference;
    juce::TextButton patterns[3], idea, pick, requestAudio, again, generate;
    ModeButton modes[7];
    Tick review;
    Sentence sentence;
    Choice part, clip;
    Command split;
    juce::TextEditor bars, brief;

    static juce::String mode(int i) {
        return juce::StringArray{"Continue", "Bridge", "New part", "Transcribe", "Replace", "Split mix", "Vary"}[i];
    }
    Composer(const Song& song, const Route& route, const bool& everyPart, const std::optional<Song>& recoveredTake,
             const juce::String& paid)
        : view(song), plan(route), allParts(everyPart), recovered(recoveredTake), receipt(paid) {
        menu(division, "Arp rate", {"1/16", "1/8", "1/8 triplet", "1/32"})
            .setTooltip("Note spacing for the next local pattern. A quarter note is 960 ticks.");
        for (int i = 0; i < 3; ++i) {
            button(patterns[i], juce::StringArray{"Up", "Down", "Bounce"}[i]);
            patterns[i].setColour(juce::TextButton::textColourOffId, hues[4]);
            patterns[i].setTooltip("Create a new MIDI take locally with the selected chord notes. No API call.");
        }
        button(idea, "Use idea");
        button(pick, "Pick bars").setColour(juce::TextButton::buttonColourId, accent.withAlpha(.17f));
        pick.setColour(juce::TextButton::textColourOffId, accent);
        for (int i = 0; i < int(std::size(modes)); ++i) {
            button(modes[i], mode(i)).setToggleable(true);
            modes[i].setMouseClickGrabsKeyboardFocus(false);
        }
        add(sentence, {});
        word(part, "Request part", "Part to write");
        part.setTooltip("Write the focused part, or every audible part on every page in one request.");
        word(clip, "Request clip", "Clip to start from");
        clip.setTextWhenNothingSelected("no clip");
        clip.setTextWhenNoChoicesAvailable("no clip");
        clip.setTooltip("The clip the request starts from. The grid shows the same clips.");
        word(split, "Split into", "Identify parts");
        split.setTooltip("Identify the instruments in the mix and the parts it splits into. A paid analysis.");
        word(bars, "Output bars", "Bars to write");
        bars.setInputRestrictions(2, "0123456789");
        bars.setFont(Word::type());
        bars.setJustification(juce::Justification::centred);
        bars.setIndents(4, 0);
        for (auto id : {juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId,
                        juce::TextEditor::focusedOutlineColourId})
            bars.setColour(id, juce::Colours::transparentBlack);
        bars.setSelectAllWhenFocused(true);
        bars.setTooltip("Bars to write, 1 to 64.");
        menu(reference, "Audio reference", {"No extra recording"})
            .setTooltip("Include another recording with this request, or select No extra recording to clear it.");
        add(review, "Review").setButtonText("Retry once if no take is usable");
        review.setTitle(review.getButtonText());
        review.setMouseClickGrabsKeyboardFocus(false);
        review.setTooltip("If no take survives the local checks, send the same inputs once more. A second paid call, "
                          "so the prices show both.");
        field(brief, "Brief", "Describe the groove, harmony or change you want to hear...", 500, {}, 38)
            .setMultiLine(true, true);
        brief.setFont(font(14));
        brief.setIndents(9, 4);
        brief.setSelectAllWhenFocused(false);
        button(requestAudio, "Request audio").setColour(juce::TextButton::textColourOffId, accent);
        button(again, "Regenerate");
        button(generate, "Generate").setColour(juce::TextButton::buttonColourId, accent);
        generate.setColour(juce::TextButton::textColourOffId, ground);
    }
    // Whether each mode can run on this selection with the parts chosen, and if not, the one thing it needs.
    void offer(const Source& extra) {
        static const juce::StringArray about{
            "Write after the selected clip.",
            "Write the bars between A and B.",
            "Write a new phrase for the part, over the other parts.",
            "Turn the recording in A or B into MIDI.",
            "Write a new take in place of the selected clip. The clip stays.",
            "Estimate several MIDI parts from one mix. Check them by ear.",
            "Three versions of the selected phrase's pitches. Its timing, dynamics and bends stay."};
        for (int i = 0; i < int(std::size(modes)); ++i) {
            auto need = juce::String(plan.need);
            if (Mode(i) != view.mode) {
                auto s = view;
                s.mode = Mode(i);
                const bool band = allParts && s.mode != Mode::vary;
                auto r = route(s, band);
                if (extra && r.issue.empty() && std::any_of(r.recordings.begin(), r.recordings.end(), [&](auto slot) {
                        return s.lanes[size_t(slot.first)].at(slot.second) == extra;
                    }))
                    r = route(s, band, extra);
                need = r.need;
            }
            needs[size_t(i)] = need;
            auto& b = modes[i];
            const bool ready = need.isEmpty();
            b.setColour(juce::TextButton::textColourOffId, ready ? ink : quiet);
            b.setColour(juce::TextButton::buttonOnColourId, ready ? accent : accent.withAlpha(.17f));
            b.setColour(juce::TextButton::textColourOnId, ready ? paper : accent);
            b.setTooltip(ready ? about[i] : need);
            b.setDescription(need);
        }
        repaint();
    }
    // Says the request the plan sends, in words its controls are part of.
    void say() {
        const auto& lane = view.lane();
        const bool band = allParts && view.mode != Mode::vary;
        const auto hue = hues[view.focus];
        part.hue = clip.hue = split.hue = sentence.hue = hue;
        if (bars.findColour(juce::TextEditor::textColourId) != hue) {
            bars.setColour(juce::TextEditor::textColourId, hue);
            bars.applyColourToAllText(hue);
        }

        int audible = 0;
        for (int i = 0; i < view.count(); ++i)
            audible += view.audible(i);
        const auto whole = route(view, true);
        const int everyone = whole.issue.empty() ? int(whole.targets.size()) : audible;
        part.clear(juce::dontSendNotification);
        part.addItem(juce::String(lane.name), 1);
        part.addItem(everyone > 1 ? "all " + juce::String(everyone) + " parts" : juce::String("all parts"), 2);
        part.setSelectedId(band ? 2 : 1, juce::dontSendNotification);

        clip.clear(juce::dontSendNotification);
        for (int slot = 0; slot < 2 + int(lane.takes.size()); ++slot)
            if (lane.at(slot))
                clip.addItem(slotName(slot), slot + 1);
        // A request that cannot be sent may stop before it chooses its clips; the word then names the selected one.
        const int focus = view.focus, start = plan.issue.empty() ? plan.from[size_t(focus)] : lane.pick;
        clip.setSelectedId(lane.at(start) ? start + 1 : 0, juce::dontSendNotification);
        clip.setEnabled(clip.getNumItems() > 0);
        clip.setDescription(lane.at(start) ? origin(lane, start) : juce::String{});
        clip.tag = [this](int id) { return origin(view.lane(), id - 1); };

        const int count = plan.issue.empty() ? int(plan.targets.size()) : audible;
        split.setButtonText(juce::String(count) + (count == 1 ? " part" : " parts"));

        std::vector<Sentence::Piece> words;
        auto text = [&](juce::String w, bool strong = false) { words.push_back({w, nullptr, strong}); };
        auto put = [&](juce::Component& c, juce::String w) { words.push_back({w, &c}); };
        const juce::String length = plan.bars == 1 ? "bar" : "bars";
        auto slot = [&](int i) {
            const int s = plan.issue.empty() ? plan.from[size_t(i)] : view.lanes[size_t(i)].pick;
            return view.lanes[size_t(i)].at(s) ? slotName(s) : juce::String{};
        };
        switch (view.mode) {
        case Mode::continuation:
            text("Continue");
            put(part, part.getText());
            if (band) {
                juce::StringArray each;
                for (int i : plan.targets)
                    each.add(juce::String(view.lanes[size_t(i)].name) + " " + slot(i));
                if (!each.isEmpty()) {
                    text("from");
                    text(listText(each, font(16, true), 420), true);
                }
            } else {
                text("from");
                put(clip, clip.shown());
            }
            text("for");
            put(bars, juce::String(plan.bars));
            text(band ? length + " each" : length);
            break;
        case Mode::bridge:
            text("Bridge");
            put(part, part.getText());
            text("from");
            text(band || slot(focus).isEmpty() ? juce::String("A") : slot(focus), true);
            text("to");
            text("B", true);
            text("in");
            put(bars, juce::String(plan.bars));
            text(length);
            break;
        case Mode::part:
            text("Write");
            put(part, part.getText());
            text("for");
            put(bars, juce::String(plan.bars));
            text(length);
            break;
        case Mode::replace:
            text("Replace");
            put(part, part.getText());
            if (!band)
                put(clip, clip.shown());
            text("with");
            put(bars, juce::String(plan.bars));
            text("new " + length);
            break;
        case Mode::transcribe:
            text("Transcribe");
            put(part, part.getText());
            if (!band && plan.issue.empty())
                text(slot(focus), true);
            text("to MIDI");
            break;
        case Mode::extract: {
            text("Split");
            if (plan.issue.empty())
                text(juce::String(view.lanes[size_t(plan.mixLane)].name) + juce::String::fromUTF8(" \xc2\xb7 ") +
                         slot(plan.mixLane),
                     true);
            else
                text("a mix", true);
            text("into");
            put(split, split.getButtonText());
            break;
        }
        case Mode::vary:
            text("Write");
            text(juce::String(variationCount), true);
            text("takes of");
            text(juce::String(lane.name), true);
            put(clip, clip.shown());
            break;
        }
        sentence.say(std::move(words));
    }
    // The request as the button that sends it says it: the long form, or the short one where that does not fit.
    juce::String action(bool shortened = false) const {
        const bool band = allParts && view.mode != Mode::vary;
        const int count = int(plan.targets.size());
        const juce::String parts = juce::String(count) + (count == 1 ? " part" : " parts");
        const juce::String who = band ? parts : juce::String(view.lane().name);
        switch (view.mode) {
        case Mode::continuation:
            if (shortened)
                return "Continue";
            return band ? "Continue " + parts
                        : "Continue from " +
                              slotName(plan.issue.empty() ? plan.from[size_t(view.focus)] : view.lane().pick);
        case Mode::bridge:
            return shortened ? "Bridge" : "Bridge " + who;
        case Mode::part:
            return shortened ? "Write" : "Write " + who;
        case Mode::replace:
            return shortened ? "Replace" : "Replace " + who;
        case Mode::transcribe:
            return shortened ? "Transcribe" : "Transcribe " + who;
        case Mode::extract:
            if (count == 1)
                return shortened ? "Transcribe"
                                 : "Transcribe " + juce::String(view.lanes[size_t(plan.targets[0])].name);
            return shortened ? "Split" : "Split into " + parts;
        case Mode::vary:
            return "Write " + juce::String(variationCount) + " takes";
        }
        return {};
    }
    // Where the request's progress shows in place of the brief while it runs.
    static juce::Rectangle<int> activityArea() { return {22, 116, 862, 48}; }

  private:
    template <class C> C& word(C& c, const juce::String& id, const juce::String& title) {
        c.setName(id);
        c.setComponentID(id);
        c.setTitle(title);
        sentence.addAndMakeVisible(c);
        if constexpr (std::is_base_of_v<juce::Button, C> || std::is_base_of_v<juce::ComboBox, C>)
            c.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return c;
    }
    void layout() override {
        // The modes and the arp patterns are each one size, a fixed gap apart; the modes are grouped by what they do
        // to the selection: write after it, write beside it, read its audio.
        auto lineUp = [](auto& buttons, juce::Rectangle<int> area, int width, int gap) {
            juce::Grid row;
            row.templateRows.add(juce::Grid::TrackInfo(juce::Grid::Px(area.getHeight())));
            row.columnGap = juce::Grid::Px(gap);
            for (auto& b : buttons) {
                row.templateColumns.add(juce::Grid::TrackInfo(juce::Grid::Px(width)));
                row.items.add(juce::GridItem(b));
            }
            row.performLayout(area);
        };
        place(division, {685, 5, 108, 28});
        lineUp(patterns, at({799, 5, 3 * 88 - 5, 28}), 83, 5);
        place(idea, {1068, 6, 102, 24});
        int x = 22;
        for (auto group : {std::initializer_list<Mode>{Mode::continuation, Mode::bridge},
                           {Mode::part, Mode::replace, Mode::vary},
                           {Mode::transcribe, Mode::extract}}) {
            for (auto m : group) {
                place(modes[int(m)], {x, 46, 80, 30});
                x += 83;
            }
            x += 11;
        }
        place(pick, {1025, 47, 145, 28});
        place(sentence, {22, 83, 862, 28});
        place(reference, {900, 83, 270, 28});
        place(brief, activityArea());
        place(generate, {900, 116, 270, 48});
        place(requestAudio, {22, 166, 164, 28});
        place(review, {652, 166, 232, 28});
        place(again, {900, 166, 270, 28});
    }
    void draw(juce::Graphics& g) override {
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[size_t(lane.pick - 2)] : nullptr;
        bool hasIdea = take && !take->idea.empty();
        juce::String hint;
        switch (view.mode) {
        case Mode::continuation:
            if (recovered)
                hint = "Recover take opens the paid result in its original project.";
            break;
        case Mode::bridge:
            hint = "Supply A and B. Play context auditions the source, the missing bars and the landing.";
            break;
        case Mode::part:
            hint =
                "Describe a new section or add a line over the selected clips. Mute any parts you want to leave out.";
            break;
        case Mode::vary:
            hint = "Try tapping one key over a chord track. Vary uses your rhythm and the harmony you supply.";
            break;
        case Mode::replace:
            hint = "Replace writes alternatives against the selected clips. Choose a single lane to keep the others "
                   "intact.";
            break;
        case Mode::transcribe:
            hint = "Convert a single recording per lane to notes. Choose Split mix for a band in one recording.";
            break;
        case Mode::extract:
            hint = "Experimental. Estimate several MIDI parts from one mix. Solo the parts you want and check them by "
                   "ear.";
            break;
        }
        if (c && singleKey(*c) && !hasIdea && view.mode != Mode::vary)
            hint = "One key is enough. Choose Vary to turn this rhythm into three lines over the other parts.";
        if (lane.arpSource >= 0 && !hasIdea) {
            const auto& source = view.lanes[size_t(lane.arpSource)];
            hint = patterns[0].isEnabled()
                       ? "Build an arp locally from " + juce::String(source.name) + " " + slotName(source.pick) +
                             " or generate below."
                       : "Select pitched MIDI on " + juce::String(source.name) + " for local patterns.";
        }
        if (hasIdea || hint.isNotEmpty())
            label(g, hasIdea ? "NEXT IDEA" : "WORKFLOW", {22, 0, 94, 37}, 12, quiet, true);
        label(g, hasIdea ? juce::String(take->idea) : hint, {117, 0, lane.arpSource >= 0 ? 563 : 940, 37}, 15,
              hasIdea ? ink : muted);
        for (int i = 0; i < int(std::size(modes)); ++i)
            if (modes[i].hasKeyboardFocus(false) && needs[size_t(i)].isNotEmpty())
                label(g,
                      mode(i) + ": " + needs[size_t(i)].substring(0, 1).toLowerCase() + needs[size_t(i)].substring(1),
                      {640, 46, 375, 30}, 14, muted);
        const int left = requestAudio.isVisible() ? 198 : 22;
        label(g, receipt, {left, 166, 640 - left, 28}, 13, ink);
    }
    const Song& view;
    const Route& plan;
    const bool& allParts;
    const std::optional<Song>& recovered;
    const juce::String& receipt;
    std::array<juce::String, 7> needs;
};
} // namespace afterbar
