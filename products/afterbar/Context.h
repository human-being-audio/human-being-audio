// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Compose.h"
#include "Roll.h"

namespace afterbar {
// Something a request can carry, put in or left out with one click: a check on a filled ground when it goes, a plus in
// a dashed edge when it could, and a wave when sound goes with it.
class Chip final : public juce::Button {
  public:
    static constexpr int pad = 9, mark = 10, gap = 5, wave = 11, longest = 150;
    Offer offer;
    juce::Colour hue = accent;

    Chip() : Button({}) {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setMouseClickGrabsKeyboardFocus(false);
        setToggleable(true);
    }
    static juce::Font type() { return font(13, true); }
    static int width(const juce::String& text, bool audio) {
        return 2 * pad + mark + gap + std::min(longest, juce::GlyphArrangement::getStringWidthInt(type(), text) + 1) +
               (audio ? gap + wave : 0);
    }
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        using namespace juce;
        const bool on = getToggleState();
        const float alpha = isEnabled() ? 1.f : .45f;
        const auto area = getLocalBounds().toFloat().reduced(.5f, 2.5f);
        const float radius = area.getHeight() / 2;
        const auto fg = (on ? hue : over ? ink : muted).withMultipliedAlpha(alpha);
        if (on) {
            g.setColour(hue.withAlpha((down ? .30f : over ? .24f : .16f) * alpha));
            g.fillRoundedRectangle(area, radius);
        } else {
            Path edge, dashed;
            edge.addRoundedRectangle(area, radius);
            const float dashes[]{3.f, 3.f};
            PathStrokeType(1.f).createDashedStroke(dashed, edge, dashes, 2);
            g.setColour((over ? muted : quiet).withMultipliedAlpha(alpha));
            g.fillPath(dashed);
        }
        if (hasKeyboardFocus(true)) {
            g.setColour(ink);
            g.drawRoundedRectangle(area, radius, 1);
        }
        auto box = getLocalBounds().reduced(pad, 0);
        const auto sign = box.removeFromLeft(mark).toFloat();
        const float x = sign.getCentreX(), y = sign.getCentreY();
        Path glyph;
        if (on) {
            glyph.startNewSubPath(x - 4, y);
            glyph.lineTo(x - 1, y + 3);
            glyph.lineTo(x + 4, y - 3.5f);
        } else {
            glyph.startNewSubPath(x - 3.5f, y);
            glyph.lineTo(x + 3.5f, y);
            glyph.startNewSubPath(x, y - 3.5f);
            glyph.lineTo(x, y + 3.5f);
        }
        g.setColour(fg);
        g.strokePath(glyph, PathStrokeType(1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        box.removeFromLeft(gap);
        if (offer.audio) {
            auto bars = box.removeFromRight(wave);
            int at = bars.getX();
            for (int h : {2, 4, 6, 3, 5, 2}) {
                g.drawVerticalLine(at, y - float(h), y + float(h));
                at += 2;
            }
            box.removeFromRight(gap);
        }
        g.setFont(type());
        g.drawText(getButtonText(), box, Justification::centredLeft, true);
    }
};

// What goes with the request, as the line under its sentence: every part, print and recording it could carry, each
// one click from in or out, and the two ends, nothing and everything.
class Context final : public juce::Component {
  public:
    static constexpr int space = 6;
    std::function<void(const Offer&)> flip;
    std::function<void(bool everything)> set;
    std::function<void()> more;
    juce::TextButton none{"None"}, all{"All"}, rest;

    Context() {
        setInterceptsMouseClicks(false, true);
        for (auto* b : {&none, &all, &rest}) {
            addChildComponent(*b);
            b->setMouseCursor(juce::MouseCursor::PointingHandCursor);
            b->setMouseClickGrabsKeyboardFocus(false);
            b->setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b->setColour(juce::TextButton::textColourOffId, muted);
        }
        none.setComponentID("Context none");
        none.setTitle("Send nothing else");
        none.setTooltip("Leave every part and recording out, to write from the brief and the request's own clip.");
        none.onClick = [this] { set(false); };
        all.setComponentID("Context all");
        all.setTitle("Send every part");
        all.setTooltip("Put every part in the request.");
        all.onClick = [this] { set(true); };
        rest.setComponentID("Context more");
        rest.setTooltip("The parts, prints and recordings that do not fit on the line.");
        rest.onClick = [this] {
            auto menu = overflow();
            menu.setLookAndFeel(&getLookAndFeel());
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rest));
        };
    }
    static juce::String id(const Offer& o) {
        const juce::String lane = "Context " + juce::String(o.lane + 1);
        return o.kind == Offer::Kind::part    ? lane
               : o.kind == Offer::Kind::print ? lane + " " + stepName(o.slots[0]) + " print"
                                              : lane + " " + stepName(o.slots[0]) + " audio";
    }
    static juce::String name(const Song& song, const Offer& o, bool brief = false) {
        const juce::String part = song.lanes[size_t(o.lane)].name;
        if (o.kind == Offer::Kind::print)
            return part + (brief ? juce::String{} : " " + stepName(o.slots[0])) + " print";
        if (o.kind == Offer::Kind::recording)
            return part + " " + stepName(o.slots[0]) + " audio";
        juce::StringArray clips;
        for (int slot : o.slots)
            clips.add(stepName(slot));
        return brief || clips.isEmpty() ? part
                                        : part + " " + clips.joinIntoString(juce::String::fromUTF8(" \xe2\x80\xba "));
    }
    // The words that join the line to the sentence above it.
    static juce::String lead(const Song& song, bool band, const std::vector<Offer>& offers) {
        if (band || song.mode == Mode::extract)
            return "parts";
        if (std::any_of(offers.begin(), offers.end(), [](auto& o) { return o.on; }))
            return song.mode == Mode::continuation || song.mode == Mode::bridge || song.mode == Mode::transcribe
                       ? "with"
                       : "over";
        return song.mode == Mode::part ? "from the brief alone" : "with nothing else";
    }
    // What does not fit on the line, each still one choice from in or out.
    std::vector<Offer> hidden() const {
        std::vector<Offer> list;
        for (size_t i = 0; i < offers.size(); ++i)
            if (!chips[i]->isVisible())
                list.push_back(offers[i]);
        return list;
    }
    juce::PopupMenu overflow() {
        juce::PopupMenu menu;
        for (size_t i = 0; i < offers.size(); ++i)
            if (!chips[i]->isVisible())
                menu.addItem(chips[i]->getTitle(), true, offers[i].on, [this, o = offers[i]] { flip(o); });
        menu.addSeparator();
        menu.addItem("What the model gets...", [this] { more(); });
        return menu;
    }
    void show(const Song& song, bool band, std::vector<Offer> next) {
        offers = std::move(next);
        said = lead(song, band, offers);
        while (chips.size() < offers.size()) {
            auto& chip = *chips.emplace_back(std::make_unique<Chip>());
            addChildComponent(chip);
            chip.onClick = [this, c = &chip] { flip(c->offer); };
        }
        juce::StringArray going;
        for (size_t i = 0; i < chips.size(); ++i) {
            auto& chip = *chips[i];
            if (i >= offers.size()) {
                chip.setVisible(false);
                chip.setComponentID({});
                continue;
            }
            const auto& o = chip.offer = offers[i];
            const auto text = name(song, o);
            chip.hue = hues[o.lane];
            chip.setComponentID(id(o));
            chip.setName(id(o));
            chip.setButtonText(text);
            chip.setTitle(text);
            chip.setToggleState(o.on, juce::dontSendNotification);
            const juce::String what = o.kind == Offer::Kind::part
                                          ? (o.writes ? "The request writes this part." : "The model reads this part.")
                                      : o.kind == Offer::Kind::print ? "The model hears this print with its notes."
                                                                     : "The model hears this recording.";
            const juce::String off =
                o.kind == Offer::Kind::part
                    ? (o.writes ? "Left out. Click to write it too." : "Left out. Click to send it.")
                : o.kind == Offer::Kind::print ? "Kept local. Click to send it with its notes."
                                               : "Not sent. Click to send it, one recording at a time.";
            chip.setDescription(o.on ? "In the request" : "Not in the request");
            chip.setTooltip(o.on ? what + " Click to leave it out." : off);
            if (o.on)
                going.add(text);
        }
        briefNames.clear();
        for (auto& o : offers)
            briefNames.add(name(song, o, true));
        none.setVisible(!offers.empty());
        all.setVisible(!offers.empty());
        setTitle(going.isEmpty() ? said : said + " " + going.joinIntoString(", "));
        resized();
        repaint();
    }
    void resized() override {
        const int h = getHeight();
        int right = getWidth();
        for (auto* b : {&all, &none}) {
            b->setBounds(right - 52, 1, 52, h - 2);
            right -= 52 + 2;
        }
        right -= space;
        const int start = juce::GlyphArrangement::getStringWidthInt(font(16), said) + 1 + space;
        auto widths = [&](bool brief) {
            std::vector<int> w;
            for (size_t i = 0; i < offers.size(); ++i)
                w.push_back(Chip::width(brief ? briefNames[int(i)] : chips[i]->getTitle(), offers[i].audio));
            return w;
        };
        auto total = [&](const std::vector<int>& w) {
            int sum = start;
            for (int each : w)
                sum += each + space;
            return sum;
        };
        auto w = widths(false);
        const bool brief = total(w) > right;
        if (brief)
            w = widths(true);
        const int tail = 76;
        size_t fit = offers.size();
        if (total(w) > right) {
            int x = start;
            fit = 0;
            while (fit < w.size() && x + w[fit] + space + tail <= right)
                x += w[fit++] + space;
        }
        int x = start;
        for (size_t i = 0; i < offers.size(); ++i) {
            auto& chip = *chips[i];
            chip.setVisible(i < fit);
            chip.setButtonText(brief ? briefNames[int(i)] : chip.getTitle());
            if (i < fit) {
                chip.setBounds(x, 0, w[i], h);
                x += w[i] + space;
            }
        }
        rest.setVisible(fit < offers.size());
        rest.setButtonText("+" + juce::String(offers.size() - fit) + " more");
        rest.setTitle(rest.getButtonText());
        rest.setBounds(x, 1, tail, h - 2);
    }
    void paint(juce::Graphics& g) override {
        label(g, said, {0, 0, getWidth(), getHeight()}, 16, offers.empty() ? muted : ink);
    }

  private:
    std::vector<Offer> offers;
    std::vector<std::unique_ptr<Chip>> chips;
    juce::StringArray briefNames;
    juce::String said;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override {
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group);
    }
};
} // namespace afterbar
