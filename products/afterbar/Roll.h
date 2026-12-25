// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Processor.h"
#include <AfterbarArt.h>

namespace afterbar {
inline const juce::Colour ink{0xfff2f1ec}, muted{0xffa0a0a9}, accent{0xff79ebc3}, panel{0xff1a1a1e}, ground{0xff0b0b0e},
    line{0xff2a2a30}, paper{0xff111114}, quiet{0xff80808c};
inline const juce::Colour hues[] = {juce::Colour(0xffffb27f), accent,
                                    juce::Colour(0xffbca5ff), juce::Colour(0xff86c5ff),
                                    juce::Colour(0xffff94c8), juce::Colour(0xffeada77),
                                    juce::Colour(0xff95daff), juce::Colour(0xffc1eb83),
                                    juce::Colour(0xffff8878), juce::Colour(0xff97aaff),
                                    juce::Colour(0xff7be5de), juce::Colour(0xffffbfce),
                                    juce::Colour(0xffedb487), juce::Colour(0xffdc9eff),
                                    juce::Colour(0xff95e09e), juce::Colour(0xffcdf493)};
static_assert(std::size(hues) == maxLanes);
inline juce::Font font(float size, bool strong = false) {
    using namespace AfterbarArt;
    static auto regular = juce::Typeface::createSystemTypefaceFor(InterRegular_ttf, InterRegular_ttfSize);
    static auto bold = juce::Typeface::createSystemTypefaceFor(InterSemiBold_ttf, InterSemiBold_ttfSize);
    return juce::Font(juce::FontOptions(strong ? bold : regular).withHeight(size));
}
inline void label(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds, float size,
                  juce::Colour colour, bool strong = false,
                  juce::Justification align = juce::Justification::centredLeft) {
    g.setFont(font(size, strong));
    g.setColour(colour);
    g.drawText(text, bounds, align);
}
// The two voices every label above a section and every sheet's title use, so one level reads the same everywhere.
inline void heading(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                    juce::Colour colour = muted, juce::Justification align = juce::Justification::centredLeft) {
    label(g, text.toUpperCase(), bounds, 12, colour, true, align);
}
inline void headline(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> bounds,
                     juce::Colour colour = ink) {
    label(g, text, bounds, 28, colour, true);
}
inline juce::String noteCount(size_t count) { return juce::String(count) + (count == 1 ? " note" : " notes"); }
inline juce::String slotName(int slot) {
    if (slot < 0)
        return "Empty";
    return slot == 0 ? "A" : slot == 1 ? "B" : "Take " + juce::String(slot - 1).paddedLeft('0', 2);
}
// A, B, 01: a slot where its full name would not fit.
inline juce::String dollars(double amount) { return "$" + juce::String(amount, 4); }
inline juce::String stepName(int slot) { return slot < 2 ? slotName(slot) : juce::String(slot - 1).paddedLeft('0', 2); }
inline void waveform(juce::Graphics& g, const std::vector<float>& data, juce::Rectangle<int> box) {
    for (int x = 0; x < box.getWidth(); ++x) {
        auto a = data.begin() + std::ptrdiff_t(size_t(x) * data.size() / size_t(box.getWidth())),
             b = data.begin() + std::ptrdiff_t((size_t(x + 1)) * data.size() / size_t(box.getWidth()));
        if (a == b)
            continue;
        auto range = std::minmax_element(a, b);
        auto y = [&](float v) {
            return float(box.getCentreY()) - .49f * float(box.getHeight()) * std::clamp(v, -1.f, 1.f);
        };
        g.drawVerticalLine(box.getX() + x, y(*range.second), y(*range.first) + 1);
    }
}

inline void wave(juce::Graphics& g, const Clip& clip, juce::Rectangle<int> box) {
    if (!clip.right.empty()) {
        waveform(g, clip.audio, box.removeFromTop(box.getHeight() / 2));
        waveform(g, clip.right, box);
    } else
        waveform(g, clip.audio, box);
}

class Roll final : public juce::Component {
    static constexpr int left = 52, top = 24, velocity = 24;
    Timeline path;
    int focus = 0, length = 1, slot = 0;
    bool ensemble = false;
    juce::String sectionName(const Segment& part) const {
        if (ensemble)
            return part.offset == 0                                      ? "Sources"
                   : part.slot == 1 && part.offset == path.back().offset ? "Landing"
                                                                         : "Takes";
        const auto edited = std::find_if(path.begin(), path.end(), [&](const Segment& s) { return s.slot == slot; });
        return slotName(part.slot) + (part.slot == slot                                      ? "   /   Edit"
                                      : edited != path.end() && part.offset > edited->offset ? "   /   Landing"
                                                                                             : "   /   Lead-in");
    }
    struct Mark {
        juce::String text;
        juce::Rectangle<int> box;
    };
    // A section's name in the bar ruler: the longest form that fits before the next bar number, else a short form
    // over the section with the bar numbers under it left out.
    std::vector<Mark> marks(float measure, int every) const {
        std::vector<Mark> out;
        if (path.size() < 2 || path.back().offset == 0)
            return out;
        const auto type = font(11, true);
        const int bar = path.front().clip->grid.ticks();
        for (auto part = path.begin(); part != path.end();) {
            const auto next = std::find_if(part, path.end(), [&](auto& s) { return s.offset > part->offset; });
            const int x = left + int(float(part->offset) * dx);
            const int end = left + int(float(next == path.end() ? length : next->offset) * dx);
            const int ruled = std::min(end, left + int(float((part->offset / bar / every + 1) * every) * measure));
            const auto full = sectionName(*part).toUpperCase();
            const auto name = full.upToFirstOccurrenceOf("   /", false, false);
            const auto brief = ensemble ? name : stepName(part->slot);
            auto width = [&](const juce::String& t) { return juce::GlyphArrangement::getStringWidthInt(type, t); };
            Mark mark;
            for (const auto& t : {full, name, brief})
                if (width(t) <= ruled - x - 31) {
                    mark = {t, {x + 27, 2, ruled - x - 30, top - 3}};
                    break;
                }
            if (mark.text.isEmpty())
                for (const auto& t : {name, brief})
                    if (width(t) <= end - x - 31) {
                        mark = {t, {x + 27, 2, width(t) + 2, top - 3}};
                        break;
                    }
            out.push_back(mark);
            part = next;
        }
        return out;
    }
    float dx = 1, dy = 1;
    std::vector<juce::Rectangle<float>> hits;
    bool stretching = false;
    int motion = 0, steps = 0;

  public:
    std::function<void(int)> seek;
    const Timeline& sections() const { return path; }
    int ticks() const { return length; }
    const Segment* playing(int lane) const {
        for (auto& seg : path)
            if (seg.lane == lane && playhead >= seg.offset && playhead < seg.offset + seg.clip->ticks())
                return &seg;
        return nullptr;
    }
    void marker(juce::Graphics& g) const {
        if (playhead < 0 || path.empty())
            return;
        const auto grid = path.front().clip->grid;
        const int beat = grid.ticks() / grid.numerator;
        const float x = left + dx * float(playhead);
        g.setColour(ink.withAlpha(.075f));
        g.fillRect(left + dx * (float(playhead / beat * beat)), 0.f, dx * float(beat), float(getHeight()));
        g.setColour(ground.withAlpha(.58f));
        g.fillRect(x - 2, 0.f, 5.f, float(getHeight()));
        g.setColour(ink);
        g.fillRect(x - 1, 0.f, 2.f, float(getHeight()));
        juce::Path pin;
        pin.addTriangle(x - 6, 0, x + 6, 0, x, 9);
        g.fillPath(pin);
    }
    Source clip;
    std::optional<drums::Map> kit;
    int playhead = -1, selected = -1;
    std::function<void(int, int, int, int)> edit;
    std::function<void(juce::String)> describe;
    void display(const Song& s, Listen listen) {
        auto next = s.lane().selected();
        if (next != clip)
            selected = -1;
        clip = next;
        kit = s.lane().voice == Voice::drums ? std::optional(s.lane().kit) : std::nullopt;
        focus = s.focus;
        slot = s.lane().pick;
        ensemble = listen == Listen::song || listen == Listen::mix;
        path = timeline(s, listen);
        juce::StringArray sections;
        if (listen == Listen::context)
            for (const auto& part : path)
                sections.add(sectionName(part));
        setDescription(sections.joinIntoString(", "));
        hits.clear();
        length = 1;
        for (auto& part : path)
            length = std::max(length, part.offset + part.clip->ticks());
        repaint();
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        g.fillAll(paper);
        hits.clear();
        int h = getHeight() - top - velocity, w = getWidth() - left;
        dx = float(w) / float(length);
        int lo = 127, hi = 0;
        for (auto& part : path) {
            int margin = 0;
            for (auto b : part.clip->bends)
                margin = std::max(margin, int(std::ceil(std::abs(b.value - 8192) * part.clip->bendRange / 8192.)));
            for (auto n : part.clip->notes) {
                hi = std::max(hi, n.pitch + margin);
                lo = std::min(lo, n.pitch - margin);
            }
        }
        if (hi < lo) {
            lo = 48;
            hi = 59;
        }
        lo = std::max(0, std::min(lo - 1, 116));
        hi = std::min(127, std::max(hi + 1, lo + 11));
        dy = float(h) / (float(hi - lo + 1));
        for (int p = lo; p <= hi; ++p) {
            bool black = MidiMessage::isMidiNoteBlack(p);
            int y = top + int((float(hi - p)) * dy), end = top + int((float(hi + 1 - p)) * dy);
            g.setColour(black ? paper : juce::Colour(0xff19191e));
            g.fillRect(left, y, w, end - y);
            g.setColour(black ? line : juce::Colour(0xff58585e));
            g.fillRect(left - 12, y, 10, std::max(1, end - y - 1));
            if ((p % 12 == 0 || dy >= 13) && dy * 12 >= 13)
                label(g, MidiMessage::getMidiNoteName(p, true, true, 4), {6, y, 35, std::max(12, end - y)}, 11, muted);
        }
        label(g, "BAR", {6, 0, left, top}, 11, quiet, true);
        label(g, "VEL", {6, getHeight() - velocity, left, velocity}, 11, quiet, true);
        Grid grid = path.empty() ? Grid{} : path.front().clip->grid;
        float measure = path.empty() ? float(w) / 4 : dx * float(grid.ticks());
        int every = 1;
        while (measure * float(every) < 30)
            every *= 2;
        const auto names = marks(measure, every);
        for (int bar = 0; bar < (path.empty() ? 4 : (length + grid.ticks() - 1) / grid.ticks()); ++bar) {
            int x = left + int(float(bar) * measure);
            const Rectangle<int> number{x + 5, 0, GlyphArrangement::getStringWidthInt(font(12), String(bar + 1)), top};
            if (bar % every == 0 &&
                std::none_of(names.begin(), names.end(), [&](const Mark& m) { return m.box.intersects(number); }))
                label(g, String(bar + 1), {x + 5, 0, 35, top}, 12, muted);
            int div = measure / float(grid.numerator) > 66 ? 4 : 1;
            int count = measure / float(grid.numerator) < 6 ? 1 : grid.numerator * div;
            for (int j = 0; j < count; ++j) {
                g.setColour(j == 0 ? Colour(0xff43434b) : j % div == 0 ? line : Colour(0xff202026));
                g.drawVerticalLine(x + int(measure * float(j) / float(count)), j == 0 ? 0 : top, float(getHeight()));
            }
        }
        if (path.empty())
            label(g, "Drop MIDI or audio files here", getLocalBounds().withTrimmedTop(top), 15, muted, false,
                  Justification::centred);
        int lastOffset = -1;
        auto name = names.begin();
        for (auto& part : path) {
            auto& c = *part.clip;
            int x = left + int(float(part.offset) * dx), width = int(float(c.ticks()) * dx);
            auto tint = hues[part.lane];
            bool active = part.lane == focus && part.slot == slot;
            if (path.size() > 1 && path.back().offset > 0 && part.offset != lastOffset) {
                lastOffset = part.offset;
                auto next =
                    std::find_if(path.begin(), path.end(), [&](auto& item) { return item.offset > part.offset; });
                int sectionWidth = int((float((next == path.end() ? length : next->offset) - part.offset)) * dx);
                bool isTake = ensemble ? sectionName(part) == "Takes" : active;
                g.setColour((isTake ? hues[focus] : ink).withAlpha(isTake ? .065f : .025f));
                g.fillRect(x, 0, sectionWidth, getHeight());
                g.setColour(isTake ? hues[focus] : muted);
                g.fillRect(x, 0, sectionWidth, 2);
                if (name != names.end()) {
                    label(g, name->text, name->box, 11, isTake ? hues[focus] : muted, true);
                    ++name;
                }
            }
            if (!c.audio.empty()) {
                g.setColour(tint.withAlpha(active ? .9f : .45f));
                wave(g, c, {x, top, width, h});
            }
            for (auto n : c.notes) {
                auto rect = Rectangle<float>(float(x) + float(n.tick) * dx, top + (float(hi - n.pitch)) * dy + 1,
                                             std::max(2.f, float(n.length) * dx - 1),
                                             std::max(active ? 1.85f : 1.35f, dy - 1.15f));
                auto colour =
                    (active                                ? tint
                     : !ensemble && path.back().offset > 0 ? ink
                                                           : tint)
                        .withAlpha((active ? .5f : .17f) + float(n.velocity) * (active ? .49f : .46f) / 127.f);
                g.setColour(colour);
                g.fillRoundedRectangle(rect, 1.25f);
                float v = float((velocity - 4) * n.velocity) / 127.f;
                g.fillRect(rect.getX(), float(getHeight()) - v, 2.f, v);
                if (!active)
                    continue;
                if (!c.bends.empty() && !ensemble) {
                    auto b = std::upper_bound(c.bends.begin(), c.bends.end(), n.tick,
                                              [](int t, const Bend& event) { return t < event.tick; });
                    auto height = [&](int value) {
                        return rect.getCentreY() - (float(value - 8192)) * dy * float(c.bendRange) / 8192.f;
                    };
                    float y = height(b == c.bends.begin() ? 8192 : (b - 1)->value);
                    Path curve;
                    curve.startNewSubPath(rect.getX(), y);
                    bool moved = y != rect.getCentreY();
                    for (; b != c.bends.end() && b->tick < n.tick + n.length; ++b) {
                        y = height(b->value);
                        curve.lineTo(float(x) + float(b->tick) * dx, y);
                        moved = true;
                    }
                    if (moved) {
                        curve.lineTo(float(x) + (float(n.tick + n.length)) * dx, y);
                        g.setColour(ground.withAlpha(.85f));
                        g.strokePath(curve, PathStrokeType(3.25f));
                        g.setColour(ink);
                        g.strokePath(curve, PathStrokeType(1.4f));
                    }
                }
                if (selected == int(hits.size())) {
                    auto box = rect.translated(float(motion) * dx, float(-steps) * dy);
                    if (stretching)
                        box = rect.withWidth(std::max(1.f, rect.getWidth() + float(motion) * dx));
                    g.setColour(ink);
                    g.drawRoundedRectangle(box.expanded(1), 2, 1.4f);
                }
                hits.push_back(rect);
            }
        }
    }
    void mouseMove(const juce::MouseEvent& e) override {
        setMouseCursor(e.y < top && e.x >= left && !path.empty() ? juce::MouseCursor::PointingHandCursor
                                                                 : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.y < top && e.x >= left && !path.empty() && seek) {
            seek(std::clamp(int((float(e.x - left)) / dx), 0, length - 1));
            return;
        }
        if (!isEnabled())
            return;
        selected = -1;
        if (clip)
            for (int i = 0; i < int(hits.size()); ++i)
                if (hits[size_t(i)].expanded(1.f).contains(e.position)) {
                    selected = i;
                    stretching =
                        float(e.x) >= hits[size_t(i)].getRight() - std::min(6.f, hits[size_t(i)].getWidth() / 3);
                    break;
                }
        inspect();
        repaint();
    }
    void inspect() {
        if (!describe || !clip || selected < 0)
            return;
        using namespace juce;
        auto n = clip->notes[size_t(selected)];
        auto name = MidiMessage::getMidiNoteName(n.pitch, true, true, 4);
        if (kit) {
            const auto hit = drums::gmName(n.pitch);
            const int played = playedAs(*kit, n.pitch);
            name = (hit.empty() ? name : String(hit.data())) + ", sent on " + String(sentOn(*kit, n.pitch)) +
                   (played < 0 || played == n.pitch ? String{} : " as " + String(drums::gmName(played).data()));
        }
        describe(name + "    /    Tick " + String(n.tick) + "    /    Length " + String(n.length) +
                 "    /    Velocity " + String(n.velocity));
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (!isEnabled() || selected < 0)
            return;
        motion = int(std::round(float(e.getDistanceFromDragStartX()) / dx));
        if (!stretching)
            steps = -int(std::round(float(e.getDistanceFromDragStartY()) / dy));
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override {
        int move = std::exchange(motion, 0), pitch = std::exchange(steps, 0);
        if (isEnabled() && selected >= 0 && (move || pitch))
            edit(pitch, stretching ? 0 : move, stretching ? move : 0, 0);
    }
    bool keyPressed(const juce::KeyPress& key) override {
        using K = juce::KeyPress;
        if (!isEnabled() || selected < 0 || !edit || key.getModifiers().isCommandDown() ||
            key.getModifiers().isCtrlDown())
            return false;
        int code = key.getKeyCode();
        int x = (code == K::rightKey) - (code == K::leftKey);
        int y = (code == K::upKey) - (code == K::downKey);
        if (!x && !y)
            return false;
        if (key.getModifiers().isShiftDown()) {
            y *= 12;
            x *= 60;
        }
        if (key.getModifiers().isAltDown())
            edit(0, 0, x, y);
        else
            edit(y, x, 0, 0);
        return true;
    }
};
} // namespace afterbar
