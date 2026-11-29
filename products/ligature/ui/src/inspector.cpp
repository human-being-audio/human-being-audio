// SPDX-License-Identifier: AGPL-3.0-or-later
#include "inspector.h"

#include "timeline.h"

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace lg::ui {

namespace {
constexpr float kPadX = 14.0f;
constexpr float kTop = 12.0f;
constexpr float kContentW = 272.0f;
constexpr float kRight = kPadX + kContentW;
constexpr float kRowH = 26.0f;

// The palette constellation: the mock's 340-unit SVG drawn 244 px wide to give room for 6 voicing shapes.
constexpr float kRingSize = 244.0f;
constexpr float kRingK = kRingSize / 340.0f;
constexpr float kRingX = kPadX + (kContentW - kRingSize) * 0.5f;
constexpr float kRingY = 50.0f;
constexpr float kRingCX = kRingX + 170.0f * kRingK;
constexpr float kRingCY = kRingY + 170.0f * kRingK;
constexpr float kChipW = 58.0f * kRingK;
constexpr float kChipH = 22.0f * kRingK;
constexpr std::array<float, 3> kRingRadius{64.0f, 104.0f, 148.0f};
// Fixed chip slots (x, y from the centre, in SVG units) laid out so no two chips can touch.
constexpr std::array<std::array<float, 2>, 6> kSlots0{{{0, -58}, {62, -30}, {62, 30}, {0, 58}, {-62, 30}, {-62, -30}}};
constexpr std::array<std::array<float, 2>, 6> kSlots1{
    {{0, -100}, {86, -62}, {86, 62}, {0, 100}, {-86, 62}, {-86, -62}}};
constexpr std::array<std::array<float, 2>, 8> kSlots2{
    {{66, -140}, {140, -30}, {140, 30}, {66, 140}, {-66, 140}, {-140, 30}, {-140, -30}, {-66, -140}}};

constexpr float kCaptionY = kRingY + kRingSize - 4.0f + 4.0f;
constexpr float kChordRowsY = kCaptionY + 30.0f + 6.0f;

constexpr unsigned kRingLine = 0xff17202a;
constexpr unsigned kChipFill0 = 0xff1b2430;
constexpr unsigned kChipFill1 = 0xff141b24;
constexpr unsigned kChipFill2 = 0xff10161d;
constexpr unsigned kChipEdge0 = 0xff2e3a48;
constexpr unsigned kChipEdge1 = 0xff3b4a5a;
constexpr unsigned kLegendDash = 0xff5a6b7c;
constexpr unsigned kFnChip = 0xff1c2530;
constexpr unsigned kRouteOn = 0xff1b2028;
constexpr unsigned kRouteHover = 0xff34414f;

// "Use Cm9", right of the caption line while a chord is held on the MIDI input.
float playedWidth(const std::string& label) {
    return std::min(96.0f, std::ceil(textWidth(label, 10.5f, Weight::semibold)) + 18.0f);
}

visage::Gradient film3() {
    return visage::Gradient(colour::oklch(0.8f, 0.13f, 200.0f), colour::oklch(0.8f, 0.13f, 300.0f),
                            colour::oklch(0.85f, 0.12f, 60.0f));
}

float slotX(int ring, int j) {
    return ring == 0   ? kSlots0[static_cast<std::size_t>(j)][0]
           : ring == 1 ? kSlots1[static_cast<std::size_t>(j)][0]
                       : kSlots2[static_cast<std::size_t>(j)][0];
}
float slotY(int ring, int j) {
    return ring == 0   ? kSlots0[static_cast<std::size_t>(j)][1]
           : ring == 1 ? kSlots1[static_cast<std::size_t>(j)][1]
                       : kSlots2[static_cast<std::size_t>(j)][1];
}
int slotCount(int ring) { return ring == 2 ? 8 : 6; }

std::string barPosition(float start) {
    const int step = static_cast<int>(std::lround(start));
    std::string text = "BAR " + std::to_string(step / kStepsPerBar + 1);
    if (step % kStepsPerBar != 0)
        text += "." + std::to_string((step % kStepsPerBar) / 4 + 1);
    return text;
}

std::string ringWord(Ring r) {
    switch (r) {
    case Ring::inKey:
        return "in key";
    case Ring::borrowed:
        return "borrowed";
    case Ring::outside:
        return "outside";
    }
    return {};
}

std::string plural(int n, const char* word) { return std::to_string(n) + " " + word + (n == 1 ? "" : "s"); }

// A segmented control at the right edge of a row.
void placeRight(Segmented& seg, const Context& c, float y) {
    const float w = seg.designWidth();
    place(seg, c, kRight - w, y, w, kRowH);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------
// Density: a slider that edits live, one undo step per drag.

// Keyboard: arrows nudge it. (The shared accessibility layer only mirrors host parameters and actions, and density
// is song state, so the slider is not in the screen-reader tree.)
class Inspector::Slider final : public visage::Frame {
  public:
    explicit Slider(Context& context) : context_(context) {
        setAcceptsKeystrokes(true);
        setName("Density");
    }

    void setRole(Role role) {
        role_ = role;
        redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        const float v = context_.song().part(role_).density;
        const unsigned accent = colour::role(role_);
        const float x0 = 6.0f;
        const float tw = w - 12.0f;
        p.rect(colour::track, x0, h * 0.5f - 2.0f, tw, 4.0f, 2.0f);
        p.rect(accent, x0, h * 0.5f - 2.0f, tw * v, 4.0f, 2.0f);
        p.circle(accent, x0 + tw * v, h * 0.5f, dragging_ || hovered_ ? 7.0f : 6.0f);
        p.circle(colour::ink, x0 + tw * v, h * 0.5f, 2.0f);
        hba::ui::drawKeyboardFocus(canvas, *this, context_.scale);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(visage::MouseCursor::HorizontalResize);
        const auto pos = positionInWindow();
        const float inv = 1.0f / context_.scale;
        context_.showTooltip(this, "Drag to adjust part density · Double-click to reset to 50%",
                             (pos.x + width() * 0.5f) * inv, pos.y * inv, (pos.y + height()) * inv);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hovered_ = false;
        if (!dragging_)
            setCursorStyle(visage::MouseCursor::Arrow);
        context_.clearTooltip(this);
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup())
            return;
        context_.clearTooltip(this);
        if (e.repeatClickCount() >= 2) {
            apply(0.5f, true);
            context_.changed();
            return;
        }
        dragging_ = true;
        setCursorStyle(visage::MouseCursor::HorizontalResize);
        set(e.position.x, true);
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragging_)
            set(e.position.x, false);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        dragging_ = false;
        setCursorStyle(localBounds().contains(e.position) ? visage::MouseCursor::HorizontalResize
                                                          : visage::MouseCursor::Arrow);
        context_.changed();
        redraw();
    }
    bool keyPress(const visage::KeyEvent& key) override {
        using Key = visage::KeyCode;
        const auto code = key.keyCode();
        if (key.isMainModifier() || (code != Key::Left && code != Key::Right && code != Key::Up && code != Key::Down))
            return false;
        const float step =
            (code == Key::Left || code == Key::Down ? -1.0f : 1.0f) * (key.isShiftDown() ? 0.01f : 0.05f);
        apply(std::clamp(context_.song().part(role_).density + step, 0.0f, 1.0f), true);
        return true;
    }
    void focusChanged(bool, bool) override { redraw(); }

  private:
    void set(float x, bool gestureStart) {
        const float s = context_.scale;
        const float v = std::clamp((x / s - 6.0f) / std::max(1.0f, width() / s - 12.0f), 0.0f, 1.0f);
        apply(v, gestureStart);
    }
    void apply(float v, bool gestureStart) {
        const Role role = role_;
        context_.model.editLive([role, v, gestureStart](Document& d) { d.setDensity(role, v, gestureStart); });
        redraw();
        if (auto* p = parent())
            p->redraw();
    }

    Context& context_;
    Role role_ = Role::melody;
    bool dragging_ = false;
    bool hovered_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// The progression library, grouped by pack, scrolling.

class Inspector::Library final : public visage::ScrollableFrame {
  public:
    explicit Library(Context& context) : context_(context), rows_(context, content_) {
        addScrolledChild(&content_);
        content_.setIgnoresMouseEvents(true, true);
        content_.onDraw() += [this](visage::Canvas& canvas) { drawHeaders(canvas); };
    }

    void sync(int section) {
        const auto& sec = context_.song().sections[static_cast<std::size_t>(section)];
        const auto list = progressionsFor(sec.key.mode);
        std::vector<std::string_view> packs;
        for (const auto* p : list)
            if (std::find(packs.begin(), packs.end(), p->pack) == packs.end())
                packs.push_back(p->pack);
        headers_.clear();
        std::vector<const Progression*> ordered;
        std::vector<float> ys;
        float y = 0.0f;
        for (const auto pack : packs) {
            headers_.push_back({std::string(pack), y});
            y += 20.0f;
            for (const auto* p : list) {
                if (p->pack != pack)
                    continue;
                ordered.push_back(p);
                ys.push_back(y);
                y += 30.0f;
            }
            y += 4.0f;
        }
        rows_.resize(ordered.size());
        rowY_ = ys;
        height_ = y;
        for (std::size_t i = 0; i < ordered.size(); ++i) {
            const Progression* prog = ordered[i];
            std::string numerals;
            for (const auto& chord : realise(*prog, sec.key, sec.bars)) {
                if (!numerals.empty())
                    numerals += " ";
                numerals += analyze(chord, sec.key).numeral;
            }
            auto& row = rows_[i];
            row.setup(Control::Look::custom, std::string(prog->name), [this, section, prog] {
                context_.edit([section, prog](Document& d) { d.loadProgression(section, *prog); });
            });
            row.setAccessibleName("Progression " + std::string(prog->name) + ", " + numerals);
            row.setPainter([numerals](const Paint& p, const Control& c) {
                const float w = c.width() / p.s;
                const float h = c.height() / p.s;
                p.rect(colour::raised, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
                p.border(c.hovered() ? kRouteHover : colour::edge, 0.0f, 0.0f, w, h, 7.0f);
                const float nameW = textWidth(c.label(), 11.5f, Weight::semibold);
                p.text(c.label(), 11.5f, Weight::semibold, colour::text, 9.0f, 0.0f, nameW + 2.0f, h);
                const float avail = w - 18.0f - nameW - 8.0f;
                p.text(ellipsize(numerals, 10.5f, Weight::medium, avail), 10.5f, Weight::medium, colour::textDim,
                       w - 9.0f - avail, 0.0f, avail, h, visage::Font::kRight);
            });
        }
        layoutRows();
    }

    void resized() override {
        ScrollableFrame::resized();
        layoutRows();
    }

  private:
    void layoutRows() {
        const float s = context_.scale;
        const float w = width() / s - 8.0f;
        content_.setBounds(0.0f, 0.0f, w * s, height_ * s);
        for (std::size_t i = 0; i < rows_.size() && i < rowY_.size(); ++i)
            place(rows_[i], context_, 0.0f, rowY_[i], w, 28.0f);
        setScrollableHeight(height_ * s);
    }

    void drawHeaders(visage::Canvas& canvas) {
        const Paint p{canvas, context_.scale};
        for (const auto& [name, y] : headers_)
            p.spaced(upper(name), 9.5f, Weight::semibold, colour::textFaint, 1.0f, y + 14.0f, 0.09f);
    }

    Context& context_;
    visage::Frame content_;
    ControlPool rows_;
    std::vector<std::pair<std::string, float>> headers_;
    std::vector<float> rowY_;
    float height_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------
// Scrollable Bridge Route list (Arrangement & Modulation archetypes).

class Inspector::RouteList final : public visage::ScrollableFrame {
  public:
    explicit RouteList(Context& context) : context_(context), rows_(context, content_) {
        addScrolledChild(&content_);
        content_.setIgnoresMouseEvents(true, true);
    }

    void sync(int bridge, int categoryFilter) {
        const auto& song = context_.song();
        if (bridge < 0 || bridge >= static_cast<int>(song.bridges.size()))
            return;
        const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
        const auto allRoutes = context_.doc().routes(bridge);
        const Route current = bridgeRoute(song, bridge);
        const std::string target = song.sections[static_cast<std::size_t>(b.to)].chords.empty()
                                       ? std::string()
                                       : chordName(song.sections[static_cast<std::size_t>(b.to)].chords.front());

        std::vector<Route> shown;
        for (const auto& r : allRoutes) {
            if ((categoryFilter == 0 && r.arrangement) || (categoryFilter == 1 && !r.arrangement))
                shown.push_back(r);
        }
        rows_.resize(shown.size());
        height_ = static_cast<float>(shown.size()) * 31.0f;

        for (std::size_t i = 0; i < shown.size(); ++i) {
            const Route r = shown[i];
            auto& row = rows_[i];
            row.setup(Control::Look::custom, std::string(r.name), [this, bridge, id = r.id] {
                context_.edit([bridge, id](Document& d) { d.setRoute(bridge, id); });
            });
            row.setAccessibleName("Route " + std::string(r.name) + ", boldness " + std::to_string(r.boldness));
            row.setAnnounce(Control::Announce::choice);
            row.setOn(r.id == current.id);
            row.setTooltip(std::string(r.why));
            std::vector<std::string> chords;
            for (const auto& c : r.chords)
                chords.push_back(chordName(c));
            row.setPainter(
                [chords, target, boldness = r.boldness, arr = r.arrangement](const Paint& p, const Control& c) {
                    const float w = c.width() / p.s;
                    const float h = c.height() / p.s;
                    const unsigned accent = arr ? colour::bridgeAccent() : colour::gold();
                    p.rect(c.on() ? colour::mix(kRouteOn, accent, 0.14f) : colour::raised, 0.5f, 0.5f, w - 1.0f,
                           h - 1.0f, 6.0f);
                    p.border(c.on() ? accent : (c.hovered() ? kRouteHover : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
                    p.text(ellipsize(c.label(), 11.0f, Weight::semibold, 102.0f), 11.0f, Weight::semibold,
                           c.on() ? colour::white : colour::text, 8.0f, 0.0f, 104.0f, h);
                    // boldness dots
                    const float dotsRight = w - 7.0f;
                    for (int d = 0; d < 5; ++d)
                        p.circle(colour::withAlpha(accent, d < boldness ? 0.95f : 0.22f),
                                 dotsRight - 2.2f - static_cast<float>(4 - d) * 5.6f, h * 0.5f, 2.0f);
                    // chord preview
                    float x = 114.0f;
                    const float limit = dotsRight - 5.0f * 5.6f - 6.0f;
                    const float base = h * 0.5f + 3.6f;
                    std::string prog;
                    for (std::size_t k = 0; k < chords.size(); ++k) {
                        if (k > 0)
                            prog += " · ";
                        prog += chords[k];
                    }
                    if (!target.empty())
                        prog += " " + std::string(kArrow) + " " + target;
                    p.textAt(ellipsize(prog, 9.8f, Weight::medium, std::max(10.0f, limit - x)), 9.8f, Weight::medium,
                             colour::textDim, x, base);
                });
        }
        layoutRows();
    }

    void resized() override {
        ScrollableFrame::resized();
        layoutRows();
    }

  private:
    void layoutRows() {
        const float s = context_.scale;
        const float w = width() / s - 6.0f;
        content_.setBounds(0.0f, 0.0f, w * s, std::max(height_, 1.0f) * s);
        for (std::size_t i = 0; i < rows_.size(); ++i)
            place(rows_[i], context_, 0.0f, static_cast<float>(i) * 31.0f, w, 28.0f);
        setScrollableHeight(height_ * s);
    }

    Context& context_;
    visage::Frame content_;
    ControlPool rows_;
    float height_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------

Inspector::Inspector(Context& context)
    : Panel(context), chips_(context, *this), chordLock_(context), chordMutate_(context), backToBridge_(context),
      voicingTop_(context), voicingBot_(context), inversionDown_(context), inversionUp_(context), level_(context),
      voiceLead_(context), played_(context), styleCat_(context), partLock_(context), partOff_(context),
      partChannel_(context), partSmart_(context), partRiff_(context), styles_(context, *this), register_(context),
      rate_(context), amount_(context), clearPins_(context), mutate_(context), takes_(context, *this),
      routeCat_(context), choreoCells_(context, *this), bridgeMutate_(context), bridgeReset_(context),
      dropBreath_(context), length_(context), keys_(context, *this), keyMode_(context), bars_(context),
      deriveFromA_(context), genProgression_(context) {
    density_ = std::make_unique<Slider>(context);
    library_ = std::make_unique<Library>(context);
    routeListView_ = std::make_unique<RouteList>(context);
    for (visage::Frame* f : std::initializer_list<visage::Frame*>{
             &chordLock_,    &chordMutate_,    &backToBridge_, &voicingTop_, &voicingBot_,   &inversionDown_,
             &inversionUp_,  &level_,          &voiceLead_,    &played_,     &styleCat_,     &partLock_,
             &partOff_,      &partChannel_,    &partSmart_,    &partRiff_,   density_.get(), &register_,
             &rate_,         &amount_,         &clearPins_,    &mutate_,     &routeCat_,     routeListView_.get(),
             &bridgeMutate_, &bridgeReset_,    &dropBreath_,   &length_,     &keyMode_,      &bars_,
             &deriveFromA_,  &genProgression_, library_.get()})
        addChild(f, false);

    chordLock_.setup(Control::Look::custom, "Lock chord", [this] {
        const auto sel = context_.sel;
        if (sel.kind == SelKind::chord)
            context_.edit([sel](Document& d) { d.toggleItemChordLock(sel.item, sel.chord); });
    });
    chordLock_.setAccessibleName("Lock chord");
    chordLock_.setAnnounce(Control::Announce::toggle);
    chordLock_.setTooltip("Lock this chord block so Harmony / New Idea builds around it");
    chordLock_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const bool on = c.on();
        p.rect(on ? colour::mix(colour::raised, colour::gold(), 0.24f)
                  : (c.hovered() ? colour::mix(colour::raised, colour::white, 0.05f) : colour::raised),
               0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
        p.border(on ? colour::withAlpha(colour::gold(), 0.75f) : (c.hovered() ? colour::hoverEdge : colour::edge), 0.0f,
                 0.0f, w, h, 5.0f);
        p.lockIcon(on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim), w * 0.5f, h * 0.5f + 0.5f,
                   10.5f, on);
    });

    chordMutate_.setup(Control::Look::custom, "Mutate chord", [this] {
        const auto sel = context_.sel;
        if (sel.kind == SelKind::chord) {
            context_.edit([sel](Document& d) { d.mutateItemChord(sel.item, sel.chord); });
            if (!context_.model.telemetry().playing)
                context_.model.auditionChord(sel.item, sel.chord);
        }
    });
    chordMutate_.setAccessibleName("Mutate this chord");
    chordMutate_.setTooltip("Swap this chord for a fresh voice-led alternative");
    chordMutate_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        p.rect(c.pressed() ? colour::buttonPressed
                           : (c.hovered() ? colour::mix(colour::raised, colour::white, 0.05f) : colour::raised),
               0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
        p.border(c.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 5.0f);
        p.diceIcon(c.hovered() ? colour::text : colour::textDim, w * 0.5f, h * 0.5f, 10.5f);
    });

    backToBridge_.setup(Control::Look::button, "← Bridge", [this] {
        if (context_.sel.item.isBridge())
            context_.focusOn(context_.sel.item);
    });
    backToBridge_.setTextSize(9.5f);
    backToBridge_.setAccent(colour::bridgeAccent());
    backToBridge_.setTooltip("Return to Bridge Choreography Studio");

    bridgeMutate_.setup(Control::Look::custom, "Mutate bridge", [this] {
        if (context_.sel.item.isBridge()) {
            const int b = context_.sel.item.index;
            context_.edit([b](Document& d) { d.mutateBridgeChords(b); });
        }
    });
    bridgeMutate_.setAccessibleName("Mutate bridge chords");
    bridgeMutate_.setTooltip("Mutate bridge chords while preserving smooth voice-leading into the destination key");
    bridgeMutate_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        p.rect(c.pressed()
                   ? colour::buttonPressed
                   : (c.hovered() ? colour::mix(colour::raised, colour::bridgeAccent(), 0.22f) : colour::raised),
               0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
        p.border(c.hovered() ? colour::bridgeAccent() : colour::edge, 0.0f, 0.0f, w, h, 5.0f);
        p.diceIcon(c.hovered() ? colour::white : colour::textDim, w * 0.5f, h * 0.5f, 10.5f);
    });

    bridgeReset_.setup(Control::Look::button, "Reset", [this] {
        if (context_.sel.item.isBridge()) {
            const int b = context_.sel.item.index;
            context_.edit([b](Document& d) {
                d.resetBridgeChords(b);
                d.resetBridgeChoreo(b);
            });
        }
    });
    bridgeReset_.setTextSize(9.5f);
    bridgeReset_.setTooltip("Reset bridge chords & choreography back to the route's default");

    dropBreath_.setup(Control::Look::toggle, "Drop Breath", [this] {
        if (!context_.sel.item.isBridge())
            return;
        const int b = context_.sel.item.index;
        const bool next = !effectiveDropBreath(context_.song(), b);
        context_.edit([b, next](Document& d) { d.setBridgeDropBreath(b, next); });
    });
    dropBreath_.setAccent(colour::gold());
    dropBreath_.setTextSize(10.0f);
    dropBreath_.setAnnounce(Control::Announce::toggle);
    dropBreath_.setTooltip("Pre-Drop Breath — silences Bass & Chords right before beat 1 so the Chorus hits harder");

    deriveFromA_.setup(Control::Look::toggle, "DNA: Link A", [this] {
        const int sec = context_.sel.item.index;
        if (!context_.sel.item.isBridge() && sec > 0)
            context_.edit([sec](Document& d) { d.toggleDeriveFromA(sec); });
    });
    deriveFromA_.setAccent(colour::role(Role::melody));
    deriveFromA_.setTextSize(9.8f);
    deriveFromA_.setAnnounce(Control::Announce::toggle);
    deriveFromA_.setTooltip("Song DNA — derive this section's Melody motif & rhythm from Section A with Chorus lift");

    partSmart_.setup(Control::Look::toggle, "Hocket", [this] {
        const Role role = context_.sel.role;
        if (role == Role::arp) {
            context_.edit([](Document& d) { d.toggleHocketArp(); });
        } else if (role == Role::melody) {
            context_.edit([](Document& d) { d.toggleContraryMotion(); });
        } else if (role == Role::bass) {
            const auto cur = context_.song().kickMode;
            const auto next = cur == KickMode::off    ? KickMode::duck
                              : cur == KickMode::duck ? KickMode::lock
                                                      : KickMode::off;
            context_.edit([next](Document& d) { d.setKickMode(next); });
        } else {
            const bool vl = context_.song().voiceLead;
            context_.edit([vl](Document& d) { d.setVoiceLead(!vl); });
        }
    });
    partSmart_.setTextSize(9.8f);
    partSmart_.setAnnounce(Control::Announce::toggle);

    partRiff_.setup(Control::Look::toggle, "Rec Riff", [this] {
        const int sec = context_.focus.isBridge() ? 0 : context_.focus.index;
        context_.model.toggleRiffCapture(sec);
        context_.changed();
    });
    partRiff_.setAccent(colour::hot);
    partRiff_.setTextSize(9.5f);
    partRiff_.setAnnounce(Control::Announce::toggle);
    partRiff_.setTooltip("Record live MIDI melody riff (click again to Lock Melody & Reharmonize Chords, Bass & Arp!)");

    partLock_.setup(Control::Look::custom, "Lock part", [this] {
        const Role role = context_.sel.role;
        context_.edit([role](Document& d) { d.togglePartLock(role); });
    });
    partLock_.setAccessibleName("Lock part");
    partLock_.setAnnounce(Control::Announce::toggle);
    partLock_.setTooltip("Lock this part as an anchor during New Idea");
    partLock_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const bool on = c.on();
        p.rect(on ? colour::mix(colour::raised, colour::gold(), 0.24f)
                  : (c.hovered() ? colour::mix(colour::raised, colour::white, 0.05f) : colour::raised),
               0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
        p.border(on ? colour::withAlpha(colour::gold(), 0.75f) : (c.hovered() ? colour::hoverEdge : colour::edge), 0.0f,
                 0.0f, w, h, 5.0f);
        p.lockIcon(on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim), w * 0.5f, h * 0.5f + 0.5f,
                   11.0f, on);
    });

    partOff_.setup(Control::Look::toggle, "Off", [this] {
        const Role role = context_.sel.role;
        const auto names = styleNames(role);
        if (names.empty() || names.back() != "Off")
            return;
        const int offIdx = static_cast<int>(names.size()) - 1;
        const int cur = context_.song().part(role).style;
        const int next = (cur == offIdx) ? 0 : offIdx;
        context_.edit([role, next](Document& d) { d.setStyle(role, next); });
    });
    partOff_.setAccent(colour::hot);
    partOff_.setTextSize(10.0f);
    partOff_.setAccessibleName("Disable part");
    partOff_.setAnnounce(Control::Announce::toggle);
    partOff_.setTooltip("Turn this part off (silence generator)");

    partChannel_.setup(Control::Look::button, "CH 1", [this] {
        const Role role = context_.sel.role;
        const int cur = context_.song().part(role).midiChannel;
        const int defCh = midiChannel(role);
        visage::PopupMenu menu;
        menu.addOption(100, "Default (CH " + std::to_string(defCh) + ")").select(cur == 0);
        menu.addBreak();
        for (int ch = 1; ch <= 16; ++ch)
            menu.addOption(ch, "Channel " + std::to_string(ch)).select(cur == ch);
        menu.onSelection() = [this, role](int id) {
            const int next = id == 100 ? 0 : id;
            context_.edit([role, next](Document& d) { d.setMidiChannel(role, next); });
        };
        menu.show(&partChannel_);
    });
    partChannel_.setTextSize(10.5f);
    partChannel_.setTooltip("Choose MIDI output channel (CH 1–16) for this part");

    genProgression_.setup(Control::Look::custom, "Generate", [this] {
        const int section = context_.sel.item.index;
        context_.edit([section](Document& d) { d.mutateHarmony(section, Mutation::rewrite); });
    });
    genProgression_.setAccessibleName("Generate fresh progression in key");
    genProgression_.setTooltip("Generate a fresh in-key chord progression (keeps locked chords)");
    genProgression_.setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned accent = colour::role(Role::chords);
        p.rect(c.pressed()   ? colour::mix(colour::raised, accent, 0.28f)
               : c.hovered() ? colour::mix(colour::raised, accent, 0.18f)
                             : colour::raised,
               0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
        p.border(c.hovered() ? colour::withAlpha(accent, 0.75f) : colour::edge, 0.0f, 0.0f, w, h, 5.0f);
        p.diceIcon(c.hovered() ? colour::white : colour::textDim, 11.0f, h * 0.5f, 10.0f);
        p.text("Generate", 10.0f, Weight::semibold, c.hovered() ? colour::white : colour::textDim, 18.0f, 0.0f,
               w - 20.0f, h, visage::Font::kCenter);
    });

    const auto stepPainter = [](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        if (c.hovered())
            p.rect(colour::segmentOn, 0.0f, 0.0f, w, h, 5.0f);
        p.text(c.label(), 13.0f, Weight::semibold, c.hovered() ? colour::text : colour::textDim, 0.0f, -1.0f, w, h,
               visage::Font::kCenter);
    };
    inversionDown_.setup(Control::Look::custom, "−", [this] {
        const auto sel = context_.sel;
        context_.edit([sel](Document& d) { d.stepItemInversion(sel.item, sel.chord, -1); });
    });
    inversionDown_.setAccessibleName("Lower inversion");
    inversionDown_.setTooltip("Lower chord inversion");
    inversionDown_.setPainter(stepPainter);
    inversionUp_.setup(Control::Look::custom, "+", [this] {
        const auto sel = context_.sel;
        context_.edit([sel](Document& d) { d.stepItemInversion(sel.item, sel.chord, 1); });
    });
    inversionUp_.setAccessibleName("Raise inversion");
    inversionUp_.setTooltip("Raise chord inversion");
    inversionUp_.setPainter(stepPainter);
    voiceLead_.setup(Control::Look::toggle, "On", [this] {
        const bool on = context_.song().voiceLead;
        context_.edit([on](Document& d) { d.setVoiceLead(!on); });
    });
    voiceLead_.setAccent(colour::role(Role::chords));
    voiceLead_.setAnnounce(Control::Announce::toggle);
    voiceLead_.setTooltip("Smoothly voice-lead chord changes to minimize hand motion");

    played_.setup(Control::Look::button, "Use", [this] {
        const auto sel = context_.sel;
        if (sel.kind != SelKind::chord || playedName_.empty())
            return;
        const Chord chord = playedChord_;
        context_.edit([sel, chord](Document& d) { d.replaceItemChord(sel.item, sel.chord, chord); });
        if (!context_.model.telemetry().playing)
            context_.model.auditionChord(sel.item, sel.chord);
    });
    played_.setTextSize(10.5f);
    played_.setVisible(false);

    clearPins_.setup(Control::Look::button, "Clear", [this] {
        const ItemRef item = context_.focus;
        const Role role = context_.sel.role;
        context_.edit([item, role](Document& d) { d.clearPins(item, role); });
    });
    clearPins_.setTextSize(10.5f);
    clearPins_.setTooltip("Unpin all pinned notes in this part");
    mutate_.setup(Control::Look::custom, "Mutate", [this] {
        const Role role = context_.sel.role;
        const Mutation m = context_.mutation;
        const ItemRef focus = context_.focus;
        context_.edit([role, m, focus](Document& d) { d.mutate(role, m, focus); });
    });
    mutate_.setTooltip("Generate a fresh variation keeping pinned notes intact");
    mutate_.setPainter([this](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned accent = colour::role(context_.sel.role);
        p.rect(c.pressed() ? colour::mix(accent, colour::white, 0.2f) : accent, 0.0f, 0.0f, w, h, 7.0f);
        p.diceIcon(colour::ink, 18.0f, h * 0.5f, 12.0f);
        p.text("Mutate", 11.5f, Weight::semibold, colour::ink, 30.0f, 0.0f, w - 30.0f, h);
    });
}

Inspector::~Inspector() = default;

void Inspector::sync() {
    context_.validate();
    const auto& sel = context_.sel;
    if (sel.kind == SelKind::part)
        view_ = View::part;
    else if (sel.kind == SelKind::chord)
        view_ = View::chord;
    else if (sel.item.isBridge())
        view_ = View::bridge;
    else
        view_ = View::section;

    // Only what changes visibility is touched: hiding a frame drops its keyboard focus.
    const bool chord = view_ == View::chord;
    const bool part = view_ == View::part;
    const bool bridge = view_ == View::bridge;
    const bool section = view_ == View::section;
    if (!chord) {
        chips_.hide();
        level_.setVisible(false);
        played_.setVisible(false);
        backToBridge_.setVisible(false);
        hover_ = -1;
    } else {
        played_.setVisible(!playedName_.empty());
        backToBridge_.setVisible(sel.item.isBridge());
    }
    if (!part) {
        styles_.hide();
        takes_.hide();
        rate_.setVisible(false);
        clearPins_.setVisible(false);
        partOff_.setVisible(false);
        partRiff_.setVisible(false);
    }
    if (!bridge) {
        choreoCells_.hide();
        bridgeReset_.setVisible(false);
    }
    if (!section) {
        keys_.hide();
        deriveFromA_.setVisible(false);
    }
    for (visage::Frame* f : std::initializer_list<visage::Frame*>{
             &chordLock_, &chordMutate_, &voicingTop_, &voicingBot_, &inversionDown_, &inversionUp_, &voiceLead_})
        f->setVisible(chord);
    for (visage::Frame* f : std::initializer_list<visage::Frame*>{&styleCat_, &partLock_, &partChannel_, &partSmart_,
                                                                  density_.get(), &register_, &amount_, &mutate_})
        f->setVisible(part);
    for (visage::Frame* f : std::initializer_list<visage::Frame*>{&routeCat_, routeListView_.get(), &bridgeMutate_,
                                                                  &dropBreath_, &length_})
        f->setVisible(bridge);
    for (visage::Frame* f : std::initializer_list<visage::Frame*>{&keyMode_, &bars_, &genProgression_, library_.get()})
        f->setVisible(section);

    switch (view_) {
    case View::chord:
        syncChord();
        break;
    case View::part:
        syncPart();
        break;
    case View::bridge:
        syncBridge();
        break;
    case View::section:
        syncSection();
        break;
    }
}

// ----- chord

// A chord held on the MIDI input offers itself for the selected slot; live riff capture state updates too.
void Inspector::live() {
    const bool recNow = context_.model.riffRecording();
    if (recNow != riffRecShown_) {
        riffRecShown_ = recNow;
        partRiff_.setOn(recNow);
        partRiff_.setLabel(recNow ? "Harmonize" : "Rec Riff");
        partRiff_.redraw();
    }
    const auto held = context_.model.playedChord();
    const std::string name = held ? chordName(*held) : std::string();
    if (name == playedName_)
        return;
    playedName_ = name;
    if (held)
        playedChord_ = *held;
    played_.setLabel("Use " + name);
    played_.setAccessibleName("Use the played chord " + name + " here");
    played_.setVisible(view_ == View::chord && !name.empty());
    layoutChildren();
    redraw();
}

void Inspector::syncChord() {
    const ItemRef item = context_.sel.item;
    const int index = context_.sel.chord;
    auto& pattern = context_.doc().pattern(item);
    const auto& span = pattern.spans[static_cast<std::size_t>(index)];
    const Chord& chord = span.chord;

    palette_ = context_.doc().palette(item, index);
    chipEntry_.clear();
    chipSlot_.clear();
    for (int ring = 0; ring < 3; ++ring) {
        int used = 0;
        for (std::size_t e = 0; e < palette_.size() && used < slotCount(ring); ++e) {
            if (static_cast<int>(palette_[e].ring) != ring)
                continue;
            chipEntry_.push_back(static_cast<int>(e));
            chipSlot_.push_back({ring, used});
            ++used;
        }
    }
    if (hover_ >= static_cast<int>(chipEntry_.size()))
        hover_ = -1;
    chips_.resize(chipEntry_.size());
    for (std::size_t i = 0; i < chipEntry_.size(); ++i) {
        const int chip = static_cast<int>(i);
        const PaletteEntry entry = palette_[static_cast<std::size_t>(chipEntry_[i])];
        auto& c = chips_[i];
        const std::string name = chordName(entry.chord);
        c.setup(Control::Look::custom, name, [this, item, index, entry] {
            const Chord replacement = entry.chord;
            context_.edit([item, index, replacement](Document& d) { d.replaceItemChord(item, index, replacement); });
            if (!context_.model.telemetry().playing)
                context_.model.auditionChord(item, index);
        });
        c.setAccessibleName("Swap to " + name + ", " + ringWord(entry.ring));
        c.onHover = [this, chip](bool on) {
            if (on)
                hover_ = chip;
            else if (hover_ == chip)
                hover_ = -1;
            redraw();
        };
        c.setPainter([entry, name](const Paint& p, const Control& ctl) {
            const float w = ctl.width() / p.s;
            const float h = ctl.height() / p.s;
            const int ring = static_cast<int>(entry.ring);
            const float r = h * 0.5f;
            p.rect(ring == 0 ? kChipFill0 : ring == 1 ? kChipFill1 : kChipFill2, 0.5f, 0.5f, w - 1.0f, h - 1.0f, r);
            if (ctl.hovered())
                p.border(colour::focusRing, 0.0f, 0.0f, w, h, r, 1.1f);
            else if (ring == 0)
                p.border(kChipEdge0, 0.0f, 0.0f, w, h, r, 1.0f);
            else if (ring == 1)
                p.dashedRoundRect(kChipEdge1, 0.5f, 0.5f, w - 1.0f, h - 1.0f, r, 1.0f, 2.5f * kRingK * 1.2f,
                                  2.0f * kRingK * 1.2f);
            else {
                p.canvas.setColor(visage::Brush::linear(film3(), {0.0f, 0.0f}, {p.px(w), 0.0f}));
                p.canvas.roundedRectangleBorder(0.0f, 0.0f, p.px(w), p.px(h), p.px(r), std::max(1.0f, p.px(1.0f)));
            }
            const float size = name.size() > 7 ? 7.9f : 8.6f;
            p.text(ellipsize(name, size, Weight::semibold, w - 4.0f), size, Weight::semibold,
                   ring == 2 ? 0xffcfd8e2u : colour::text, 0.0f, 0.0f, w, h, visage::Font::kCenter);
        });
    }

    chordLock_.setOn(chord.locked);
    const int vs = static_cast<int>(chord.style);
    voicingTop_.set(
        {"Close", "Drop 2", "Spread"}, vs >= 0 && vs <= 2 ? vs : -1,
        [this, item, index](int v) {
            context_.edit(
                [item, index, v](Document& d) { d.setItemVoicingStyle(item, index, static_cast<VoicingStyle>(v)); });
        },
        "Voicing row 1", 0.0f, 10.5f, 12.0f);
    voicingBot_.set(
        {"Shell", "Quartal", "Open"}, vs >= 3 && vs <= 5 ? vs - 3 : -1,
        [this, item, index](int v) {
            context_.edit([item, index, v](Document& d) {
                d.setItemVoicingStyle(item, index, static_cast<VoicingStyle>(v + 3));
            });
        },
        "Voicing row 2", 0.0f, 10.5f, 12.0f);
    if (hasLadder(chord.family))
        level_.set(
            {"Triad", "7", "9", "11+"}, levelOf(chord),
            [this, item, index](int level) {
                context_.edit([item, index, level](Document& d) { d.setItemLevel(item, index, level); });
            },
            "Colour");
    voiceLead_.setLabel(context_.song().voiceLead ? "On" : "Off");
    voiceLead_.setOn(context_.song().voiceLead);
    voiceLead_.setAccessibleName(std::string("Voice-leading ") + (context_.song().voiceLead ? "on" : "off"));
    inversionDown_.setEnabled(chord.inversion > -2);
    inversionUp_.setEnabled(chord.inversion < 2);

    level_.setVisible(hasLadder(chord.family));
}

void Inspector::drawChord(const Paint& p) {
    const ItemRef item = context_.sel.item;
    const int index = context_.sel.chord;
    const auto& song = context_.song();
    auto& pattern = context_.doc().pattern(item);
    if (index < 0 || index >= static_cast<int>(pattern.spans.size()))
        return;
    const auto& span = pattern.spans[static_cast<std::size_t>(index)];
    const Key refKey = item.isBridge() ? pattern.toKey : song.sections[static_cast<std::size_t>(item.index)].key;
    const float hue = keyHue(refKey);

    const std::string eyebrow =
        item.isBridge()
            ? ("BRIDGE · " + itemLetters(song, item) + " · " + barPosition(span.start))
            : (sectionLetter(item.index) + " · " + upper(song.sections[static_cast<std::size_t>(item.index)].name) +
               " · " + barPosition(span.start));
    drawHeader(p, eyebrow, chordName(span.chord), context_.lens ? numeralText(pattern, span) : std::string(), 0,
               item.isBridge() ? 78.0f : 74.0f);
    // function word chip (the theory lens)
    if (context_.lens && !item.isBridge()) {
        const std::string word(functionWord(span.analysis.function));
        const float ww = spacedWidth(word, 9.0f, Weight::semibold, 0.1f);
        p.rect(kFnChip, kRight - ww - 12.0f, 33.0f, ww + 12.0f, 15.0f, 4.0f);
        p.spaced(word, 9.0f, Weight::semibold, colour::textDim, kRight - ww - 6.0f, 44.0f, 0.1f);
    }

    // rings
    for (float r : kRingRadius)
        p.ring(kRingLine, kRingCX, kRingCY, r * kRingK, 1.0f);
    const float cr = 28.0f * kRingK;
    p.circle(colour::mix(colour::panel, colour::oklch(0.6f, 0.12f, hue), 0.3f), kRingCX, kRingCY, cr);
    p.ring(colour::oklch(0.75f, 0.13f, hue), kRingCX, kRingCY, cr, 1.3f);
    const std::string name = chordName(span.chord);
    const float cs = (name.size() > 6 ? 11.0f : 13.0f) * kRingK * 1.08f;
    p.text(ellipsize(name, cs, Weight::semibold, 2.0f * cr), cs, Weight::semibold, colour::white, kRingCX - 30.0f,
           kRingCY - 10.0f, 60.0f, 20.0f, visage::Font::kCenter);

    // caption: the hovered chip, or the legend
    if (hover_ >= 0 && hover_ < static_cast<int>(chipEntry_.size())) {
        const float captionW = playedName_.empty() ? kContentW : kContentW - playedWidth(played_.label()) - 8.0f;
        const auto& entry = palette_[static_cast<std::size_t>(chipEntry_[static_cast<std::size_t>(hover_)])];
        const std::string cn = chordName(entry.chord);
        p.textAt(ellipsize(cn, 11.0f, Weight::semibold, captionW), 11.0f, Weight::semibold, colour::text, kPadX,
                 kCaptionY + 11.0f);
        const float cw = std::min(captionW, textWidth(cn, 11.0f, Weight::semibold));
        const std::string numeral = context_.lens ? " · " + analyze(entry.chord, refKey).numeral : std::string();
        p.textAt(ellipsize(numeral + " · " + ringWord(entry.ring), 11.0f, Weight::medium, captionW - cw), 11.0f,
                 Weight::medium, colour::textDim, kPadX + cw, kCaptionY + 11.0f);
        p.textAt(ellipsize("Keeps " + plural(entry.sharedBefore, "note") + " from the chord before, " +
                               std::to_string(entry.sharedAfter) + " after.",
                           11.0f, Weight::medium, captionW),
                 11.0f, Weight::medium, colour::textDim, kPadX, kCaptionY + 26.0f);
    } else {
        float x = kPadX;
        const float y = kCaptionY + 6.0f;
        p.rect(kChipEdge0, x, y, 9.0f, 9.0f, 3.0f);
        p.textAt("In key", 10.0f, Weight::medium, colour::textDim, x + 13.0f, y + 8.5f);
        x += 13.0f + textWidth("In key", 10.0f) + 10.0f;
        p.dashedRoundRect(kLegendDash, x + 0.5f, y + 0.5f, 8.0f, 8.0f, 2.5f, 1.0f, 2.0f, 1.5f);
        p.textAt("Borrowed", 10.0f, Weight::medium, colour::textDim, x + 13.0f, y + 8.5f);
        x += 13.0f + textWidth("Borrowed", 10.0f) + 10.0f;
        p.hgrad(film3(), x, y, 9.0f, 9.0f, 3.0f);
        p.textAt("Outside", 10.0f, Weight::medium, colour::textDim, x + 13.0f, y + 8.5f);
    }

    rowLabel(p, "Voicing", kChordRowsY + 10.0f);
    rowLabel(p, "Inversion", kChordRowsY + 54.0f);
    const float sx = kRight - 74.0f;
    const float sy = kChordRowsY + 54.0f;
    p.rect(colour::raised, sx + 0.5f, sy + 0.5f, 73.0f, kRowH - 1.0f, 7.0f);
    p.border(colour::edge, sx, sy, 74.0f, kRowH, 7.0f);
    const int inv = span.chord.inversion;
    p.text((inv > 0 ? "+" : "") + std::to_string(inv), 11.5f, Weight::semibold, colour::text, sx + 26.0f, sy, 22.0f,
           kRowH, visage::Font::kCenter);
    rowLabel(p, "Colour", kChordRowsY + 86.0f);
    if (!hasLadder(span.chord.family))
        p.text("fixed for this chord", 11.5f, Weight::semibold, colour::textFaint, kPadX, kChordRowsY + 86.0f,
               kContentW, kRowH, visage::Font::kRight);
    rowLabel(p, "Voice-leading", kChordRowsY + 118.0f);
}

// ----- part

void Inspector::syncPart() {
    const Role role = context_.sel.role;
    const auto& part = context_.song().part(role);
    const unsigned accent = colour::role(role);
    const auto catalog = styleCatalog(role);
    const auto cats = styleCategories(role);

    // Sync active category tab whenever the selected role or its active style changes externally (e.g. lane < >
    // arrows).
    if (role != lastPartRole_ || part.style != lastPartStyle_) {
        lastPartRole_ = role;
        lastPartStyle_ = part.style;
        if (part.style >= 0 && static_cast<std::size_t>(part.style) < catalog.size()) {
            const auto catName = catalog[static_cast<std::size_t>(part.style)].category;
            for (std::size_t ci = 0; ci < cats.size(); ++ci)
                if (cats[ci] == catName)
                    activeCategory_ = static_cast<int>(ci);
        }
    }
    activeCategory_ = std::clamp(activeCategory_, 0, std::max(0, static_cast<int>(cats.size()) - 1));

    std::vector<std::string> catLabels;
    for (auto cName : cats)
        catLabels.emplace_back(cName);
    styleCat_.set(
        catLabels, activeCategory_,
        [this](int idx) {
            activeCategory_ = idx;
            syncPart();
            layoutChildren();
            redraw();
        },
        "Shape category", 0.0f, 10.5f, 14.0f);
    for (std::size_t ci = 0; ci < cats.size(); ++ci)
        styleCat_.setOptionAccent(ci, accent);

    partLock_.setOn(part.locked);
    const bool hasOff = !catalog.empty() && catalog.back().name == "Off";
    partOff_.setVisible(hasOff);
    if (hasOff)
        partOff_.setOn(styleIsOff(role, part.style));

    const int ch = context_.song().channelFor(role);
    const bool customCh = part.midiChannel > 0;
    partChannel_.setLabel("CH " + std::to_string(ch));
    partChannel_.setAccent(customCh ? accent : 0u);

    const auto& s = context_.song();
    partSmart_.setAccent(accent);
    if (role == Role::arp) {
        partSmart_.setLabel("Hocket Melody");
        partSmart_.setOn(s.hocketArp);
        partSmart_.setTooltip("Arp yields cleanly during Melody notes and blooms in rests (call & response)");
    } else if (role == Role::melody) {
        partSmart_.setLabel("Contrary Bass");
        partSmart_.setOn(s.contraryMotion);
        partSmart_.setTooltip("Bias Melody to move in contrary motion against Bass changes");
    } else if (role == Role::bass) {
        partSmart_.setLabel(s.kickMode == KickMode::off    ? "Kick: Off"
                            : s.kickMode == KickMode::duck ? "Kick: Duck"
                                                           : "Kick: Lock");
        partSmart_.setOn(s.kickMode != KickMode::off);
        partSmart_.setTooltip("Cycle Kick Pocket (Off → Duck Bass around kick → Lock Bass to kick)");
    } else {
        partSmart_.setLabel("Voice-Lead");
        partSmart_.setOn(s.voiceLead);
        partSmart_.setTooltip("Smoothly voice-lead chord changes");
    }
    partRiff_.setVisible(role == Role::melody);
    if (role == Role::melody) {
        const bool rec = context_.model.riffRecording();
        riffRecShown_ = rec;
        partRiff_.setOn(rec);
        partRiff_.setLabel(rec ? "Harmonize" : "Rec Riff");
    }

    // Build 2-column visual Shape Cards with live 16-step rhythm silhouettes for the active category!
    std::vector<int> shownStyles;
    const auto wantCat = cats[static_cast<std::size_t>(activeCategory_)];
    for (std::size_t i = 0; i < catalog.size(); ++i)
        if (catalog[i].category == wantCat)
            shownStyles.push_back(static_cast<int>(i));

    styles_.resize(shownStyles.size());
    styleRects_.clear();
    const float cardW = (kContentW - 6.0f) * 0.5f;
    constexpr float cardH = 30.0f;
    float y = 84.0f;
    for (std::size_t idx = 0; idx < shownStyles.size(); ++idx) {
        const int style = shownStyles[idx];
        const auto& info = catalog[static_cast<std::size_t>(style)];
        auto& card = styles_[idx];
        card.setup(Control::Look::custom, std::string(info.name),
                   [this, role, style] { context_.edit([role, style](Document& d) { d.setStyle(role, style); }); });
        card.setAccessibleName(std::string(roleName(role)) + " shape " + std::string(info.name));
        card.setAnnounce(Control::Announce::choice);
        card.setOn(part.style == style);
        const std::uint16_t mask = info.glyphMask;
        card.setPainter([accent, mask](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float h = c.height() / p.s;
            const bool on = c.on();
            const unsigned fill = c.pressed()   ? colour::buttonPressed
                                  : on          ? colour::mix(colour::raised, accent, 0.20f)
                                  : c.hovered() ? colour::mix(colour::raised, colour::white, 0.05f)
                                                : colour::raised;
            p.rect(fill, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 6.0f);
            p.border(on ? accent : (c.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
            p.textAt(ellipsize(c.label(), 10.5f, Weight::semibold, w - 14.0f), 10.5f, Weight::semibold,
                     on ? colour::white : (c.hovered() ? colour::text : colour::textDim), 8.0f, 14.5f);
            // 16-step micro rhythm silhouette strip
            const float gx = 8.0f;
            const float gw = w - 16.0f;
            const float sw = gw / 16.0f;
            for (int st = 0; st < 16; ++st) {
                const bool hit = ((mask >> static_cast<unsigned>(st)) & 1u) != 0u;
                const unsigned col = hit ? colour::withAlpha(accent, on ? 0.95f : (c.hovered() ? 0.72f : 0.45f))
                                         : colour::withAlpha(colour::track, 0.7f);
                const float bh = hit ? 4.5f : 1.5f;
                const float by = h - 5.0f - bh;
                p.rect(col, gx + static_cast<float>(st) * sw, by, std::max(1.4f, sw - 1.4f), bh, 0.8f);
            }
        });
        const float col = static_cast<float>(idx % 2);
        const float row = static_cast<float>(idx / 2);
        styleRects_.push_back({kPadX + col * (cardW + 6.0f), y + row * (cardH + 5.0f), cardW});
    }
    const int rows = static_cast<int>((shownStyles.size() + 1) / 2);
    stylesBottom_ = y + static_cast<float>(std::max(1, rows)) * (cardH + 5.0f) - 5.0f;

    density_->setRole(role);
    density_->setName(std::string(roleName(role)) + " density");
    register_.set(
        {"Low", "Mid", "High"}, part.reg + 1,
        [this, role](int i) { context_.edit([role, i](Document& d) { d.setRegister(role, i - 1); }); }, "Register");
    const bool rate = rateApplies(role, part.style);
    if (rate)
        rate_.set(
            {"½×", "1×", "2×"},
            part.rate < 0.75f  ? 0
            : part.rate > 1.5f ? 2
                               : 1,
            [this, role](int i) {
                const float r = i == 0 ? 0.5f : i == 1 ? 1.0f : 2.0f;
                context_.edit([role, r](Document& d) { d.setRate(role, r); });
            },
            "Rate");
    amount_.set(
        {"Nudge", "Twist", "Rewrite"}, static_cast<int>(context_.mutation),
        [this](int i) {
            context_.mutation = static_cast<Mutation>(i);
            context_.changed();
        },
        "Mutate amount");
    const int pins = context_.doc().pinCount(context_.focus, role);
    clearPins_.setAccessibleName("Clear " + plural(pins, "pin"));
    mutate_.setAccessibleName("Mutate " + std::string(roleName(role)) + " (" +
                              std::string(mutationName(context_.mutation)) + ")");

    takePatterns_.clear();
    takes_.resize(4);
    for (int k = 1; k <= 4; ++k) {
        takePatterns_.push_back(context_.doc().previewTake(context_.focus, role, k));
        auto& take = takes_[static_cast<std::size_t>(k - 1)];
        take.setup(Control::Look::custom, "Take " + std::to_string(k),
                   [this, role, k] { context_.edit([role, k](Document& d) { d.applyTake(role, k); }); });
        take.setAccessibleName("Use take " + std::to_string(k) + " for " + std::string(roleName(role)));
        take.setPainter([this, k, accent, role](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float h = c.height() / p.s;
            p.rect(colour::cell, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
            p.border(c.hovered() ? accent : colour::edge, 0.0f, 0.0f, w, h, 7.0f);
            if (static_cast<std::size_t>(k - 1) >= takePatterns_.size())
                return;
            const auto& pat = takePatterns_[static_cast<std::size_t>(k - 1)];
            int lo = 127;
            int hi = 0;
            for (const auto& n : pat.notes) {
                if (n.role != role)
                    continue;
                lo = std::min(lo, n.pitch);
                hi = std::max(hi, n.pitch + 1);
            }
            if (hi < lo)
                return;
            const float total = static_cast<float>(std::max(1, pat.totalSteps()));
            const float iw = w - 4.0f;
            const float ih = h - 4.0f;
            for (const auto& n : pat.notes) {
                if (n.role != role)
                    continue;
                const float nx = 2.0f + n.start / total * iw;
                const float ny =
                    2.0f + 4.0f + static_cast<float>(hi - n.pitch) / static_cast<float>(hi - lo + 1) * (ih - 8.0f);
                p.rect(accent, nx, ny, std::max(1.2f, n.dur / total * iw - 0.4f), 2.4f);
            }
        });
    }

    rate_.setVisible(rate);
    clearPins_.setVisible(role != Role::chords && pins > 0);
    mutate_.redraw();
}

void Inspector::drawPart(const Paint& p) {
    const Role role = context_.sel.role;
    const auto& part = context_.song().part(role);
    const int ch = context_.song().channelFor(role);
    drawHeader(p, "PART · MIDI CHANNEL " + std::to_string(ch) + (part.locked ? " · LOCKED" : ""),
               std::string(roleName(role)), "", colour::role(role));
    float y = stylesBottom_ + 9.0f;
    rowLabel(p, "Density", y);
    const int pct = static_cast<int>(std::lround(std::clamp(part.density, 0.0f, 1.0f) * 100.0f));
    p.text(std::to_string(pct) + "%", 10.5f, Weight::medium, colour::textFaint, kPadX + 54.0f, y, 42.0f, kRowH);
    y += kRowH + 7.0f;
    rowLabel(p, "Register", y);
    y += kRowH + 7.0f;
    rowLabel(p, "Rate", y);
    if (!rateApplies(role, part.style)) {
        const auto names = styleNames(role);
        const std::string style = part.style >= 0 && static_cast<std::size_t>(part.style) < names.size()
                                      ? std::string(names[static_cast<std::size_t>(part.style)])
                                      : std::string();
        p.text(role == Role::melody ? "follows the phrase" : "set by " + style, 11.0f, Weight::semibold,
               colour::textFaint, kPadX, y, kContentW, kRowH, visage::Font::kRight);
    }
    y += kRowH + 7.0f;
    rowLabel(p, "Mutate", y);
    y += kRowH + 7.0f;
    const int pins = context_.doc().pinCount(context_.focus, role);
    std::string note = role == Role::chords ? "Chords follow harmony"
                       : pins > 0           ? std::to_string(pins) + " pinned here"
                                            : "Click note to pin";
    p.text(ellipsize(note, 10.5f, Weight::medium, kContentW - 110.0f), 10.5f, Weight::medium, colour::textFaint, kPadX,
           y, kContentW - 100.0f, kRowH);
    y += kRowH + 8.0f;
    p.spaced("OTHER TAKES", 9.5f, Weight::semibold, colour::textFaint, kPadX, y + 9.0f, 0.09f);
}

// ----- bridge (Wave 1 Bridge Choreography Studio)

void Inspector::syncBridge() {
    const int bridge = context_.sel.item.index;
    const auto& song = context_.song();
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    const Route current = bridgeRoute(song, bridge);

    if (bridge != lastBridgeIdx_) {
        lastBridgeIdx_ = bridge;
        routeCategory_ = current.arrangement ? 0 : 1;
    }

    why_ = wrapText(current.why, 10.2f, Weight::medium, kContentW);
    if (why_.size() > 2)
        why_.resize(2);

    routeCat_.set(
        {"Arrangement", "Modulation"}, routeCategory_,
        [this](int idx) {
            routeCategory_ = idx;
            syncBridge();
            layoutChildren();
            redraw();
        },
        "Bridge route type", 0.0f, 10.0f, 12.0f);
    routeCat_.setOptionAccent(0, colour::bridgeAccent());
    routeCat_.setOptionAccent(1, colour::gold());
    routeListView_->sync(bridge, routeCategory_);

    bridgeReset_.setVisible(!b.customChords.empty() || b.customChoreo || b.dropBreath >= 0);

    // 4-lane x 4-quarter Transition Choreography Matrix!
    static constexpr std::array<Role, 4> kRows{Role::melody, Role::chords, Role::arp, Role::bass};
    const BridgeChoreo choreo = effectiveBridgeChoreo(song, bridge);
    choreoCells_.resize(16);
    for (int r = 0; r < 4; ++r) {
        const Role role = kRows[static_cast<std::size_t>(r)];
        const unsigned rCol = colour::role(role);
        for (int q = 0; q < 4; ++q) {
            const std::size_t idx = static_cast<std::size_t>(r * 4 + q);
            const auto mode = choreo[static_cast<std::size_t>(role)][static_cast<std::size_t>(q)];
            auto& cell = choreoCells_[idx];
            const std::string lbl = mode == BridgeRoleMode::play    ? "PLAY"
                                    : mode == BridgeRoleMode::build ? "BUILD"
                                    : mode == BridgeRoleMode::fill  ? "FILL"
                                                                    : "DROP";
            cell.setup(Control::Look::custom, lbl, [this, bridge, role, q] {
                context_.edit([bridge, role, q](Document& d) { d.cycleBridgeChoreo(bridge, role, q); });
            });
            cell.setTooltip(std::string(roleName(role)) + " Q" + std::to_string(q + 1) + " (" + lbl +
                            ") · Click to cycle Play → Build → Fill → Drop");
            cell.setPainter([mode, rCol](const Paint& p, const Control& c) {
                const float w = c.width() / p.s;
                const float h = c.height() / p.s;
                if (mode == BridgeRoleMode::drop) {
                    p.rect(0xff0d1218u, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
                    p.dashedRoundRect(colour::withAlpha(colour::hot, c.hovered() ? 0.90f : 0.55f), 0.5f, 0.5f, w - 1.0f,
                                      h - 1.0f, 5.0f, 1.0f, 3.0f, 2.0f);
                    p.text(c.label(), 8.8f, Weight::semibold, colour::hot, 0.0f, 0.0f, w, h, visage::Font::kCenter);
                } else {
                    const unsigned acc = mode == BridgeRoleMode::build  ? colour::gold()
                                         : mode == BridgeRoleMode::fill ? colour::bridgeAccent()
                                                                        : rCol;
                    const float tint = c.hovered() ? 0.30f : (mode == BridgeRoleMode::play ? 0.16f : 0.24f);
                    p.rect(colour::mix(colour::raised, acc, tint), 0.5f, 0.5f, w - 1.0f, h - 1.0f, 5.0f);
                    p.border(colour::withAlpha(acc, c.hovered() ? 0.92f : 0.62f), 0.0f, 0.0f, w, h, 5.0f);
                    p.text(c.label(), 8.8f, Weight::semibold, colour::white, 0.0f, 0.0f, w, h, visage::Font::kCenter);
                }
            });
        }
    }

    dropBreath_.setOn(effectiveDropBreath(song, bridge));
    length_.set(
        {"1", "2", "4", "8", "16"},
        b.bars == 1    ? 0
        : b.bars == 2  ? 1
        : b.bars == 4  ? 2
        : b.bars == 8  ? 3
        : b.bars == 16 ? 4
                       : -1,
        [this, bridge](int i) {
            static constexpr std::array<int, 5> kLens{1, 2, 4, 8, 16};
            const int bars = kLens[static_cast<std::size_t>(std::clamp(i, 0, 4))];
            context_.edit([bridge, bars](Document& d) { d.setBridgeBars(bridge, bars); });
        },
        "Bridge length in bars", 26.0f, 10.5f, 10.0f);
}

void Inspector::drawBridge(const Paint& p) {
    const int bridge = context_.sel.item.index;
    const auto& song = context_.song();
    const auto& b = song.bridges[static_cast<std::size_t>(bridge)];
    const Key from = song.sections[static_cast<std::size_t>(b.from)].key;
    const Key to = song.sections[static_cast<std::size_t>(b.to)].key;
    drawHeader(p,
               "BRIDGE · " + upper(song.sections[static_cast<std::size_t>(b.from)].name) + " " + std::string(kArrow) +
                   " " + upper(song.sections[static_cast<std::size_t>(b.to)].name),
               std::string(bridgeRoute(song, bridge).name),
               keyName(from) + " " + std::string(kArrow) + " " + keyName(to), 0, 26.0f);

    // morph bar: key A to key B, chords & pivots marked
    const float my = 54.0f;
    p.hgrad(colour::oklch(0.68f, 0.15f, keyHue(from)), colour::oklch(0.8f, 0.14f, keyHue(to)), kPadX, my, kContentW,
            24.0f, 7.0f);
    auto& pattern = context_.doc().pattern(ItemRef::bridge(bridge));
    const float total = static_cast<float>(std::max(1, pattern.totalSteps()));
    for (const auto& span : pattern.spans) {
        const float x = kPadX + span.start / total * kContentW;
        const float w = span.dur / total * kContentW;
        if (span.start > 0.0f)
            p.rect(colour::withAlpha(colour::ink, 0.35f), x - 0.5f, my, 1.0f, 24.0f);
        if (span.pivot) {
            p.border(colour::gold(), x + 0.75f, my + 0.75f, w - 1.5f, 22.5f, 6.0f, 1.5f);
            if (w > 36.0f)
                p.text("PIVOT", 9.0f, Weight::semibold, colour::ink, x, my, w, 24.0f, visage::Font::kCenter);
            else if (w > 22.0f)
                p.text("PIV", 8.0f, Weight::semibold, colour::ink, x, my, w, 24.0f, visage::Font::kCenter);
        } else if (w > 22.0f) {
            const float fsz = w < 36.0f ? 8.0f : 9.2f;
            p.text(ellipsize(chordName(span.chord), fsz, Weight::semibold, w - 4.0f), fsz, Weight::semibold,
                   colour::withAlpha(colour::ink, 0.82f), x, my, w, 24.0f, visage::Font::kCenter);
        } else if (w > 13.0f) {
            p.text(pcName(span.chord.root), 7.5f, Weight::semibold, colour::withAlpha(colour::ink, 0.80f), x, my, w,
                   24.0f, visage::Font::kCenter);
        }
    }

    float y = my + 24.0f + 5.0f;
    for (const auto& line : why_) {
        p.textAt(line, 10.2f, Weight::medium, colour::textDim, kPadX, y + 10.0f);
        y += 12.5f;
    }

    // Choreography Matrix header + dynamic bar-range labels for 1 / 2 / 4 / 8 / 16 bar bridges
    p.spaced("CHOREOGRAPHY", 8.6f, Weight::semibold, colour::textFaint, kPadX, 310.0f, 0.09f);
    p.text("click cells to cycle", 8.5f, Weight::medium, colour::textFaint, kPadX, 301.0f, kContentW, 11.0f,
           visage::Font::kRight);
    const std::array<const char*, 4> qNames = b.bars >= 16  ? std::array<const char*, 4>{"1–4", "5–8", "9–12", "13–16"}
                                              : b.bars >= 8 ? std::array<const char*, 4>{"1–2", "3–4", "5–6", "7–8"}
                                              : b.bars >= 4
                                                  ? std::array<const char*, 4>{"BAR 1", "BAR 2", "BAR 3", "BAR 4"}
                                              : b.bars == 1 ? std::array<const char*, 4>{"1.1", "1.2", "1.3", "DROP"}
                                                            : std::array<const char*, 4>{"1.1", "1.3", "2.1", "DROP"};
    const float cellX0 = kPadX + 44.0f;
    const float cellW = (kContentW - 44.0f - 12.0f) / 4.0f;
    for (int q = 0; q < 4; ++q)
        p.text(qNames[static_cast<std::size_t>(q)], 8.3f, Weight::semibold, q == 3 ? colour::gold() : colour::textFaint,
               cellX0 + static_cast<float>(q) * (cellW + 4.0f), 315.0f, cellW, 11.0f, visage::Font::kCenter);

    static constexpr std::array<std::pair<Role, const char*>, 4> kRoleLabels{
        {{Role::melody, "Mel"}, {Role::chords, "Chd"}, {Role::arp, "Arp"}, {Role::bass, "Bas"}}};
    for (int r = 0; r < 4; ++r) {
        const float ry = 328.0f + static_cast<float>(r) * 26.0f;
        p.circle(colour::role(kRoleLabels[static_cast<std::size_t>(r)].first), kPadX + 4.0f, ry + 11.0f, 3.0f);
        p.text(kRoleLabels[static_cast<std::size_t>(r)].second, 10.0f, Weight::semibold, colour::textDim, kPadX + 12.0f,
               ry, 30.0f, 22.0f);
    }

    rowLabel(p, "Bars", 468.0f);
}

// ----- section

void Inspector::syncSection() {
    const int section = context_.sel.item.index;
    const auto& sec = context_.song().sections[static_cast<std::size_t>(section)];
    const float hue = keyHue(sec.key);
    keys_.resize(12);
    for (int pc = 0; pc < 12; ++pc) {
        auto& key = keys_[static_cast<std::size_t>(pc)];
        key.setup(Control::Look::custom, pcName(pc), [this, section, pc, mode = sec.key.mode] {
            context_.edit([section, pc, mode](Document& d) { d.setSectionKey(section, Key{pc, mode}); });
        });
        key.setAccessibleName("Key " + pcName(pc));
        key.setAnnounce(Control::Announce::choice);
        key.setOn(sec.key.tonic == pc);
        key.setPainter([hue](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float h = c.height() / p.s;
            const unsigned accent = colour::oklch(0.72f, 0.15f, hue);
            p.rect(c.on() ? colour::mix(colour::raised, accent, 0.3f) : colour::raised, 0.5f, 0.5f, w - 1.0f, h - 1.0f,
                   6.0f);
            p.border(c.on() ? accent : (c.hovered() ? colour::hoverEdge : colour::edge), 0.0f, 0.0f, w, h, 6.0f);
            p.text(c.label(), 11.0f, Weight::semibold, c.on() || c.hovered() ? colour::text : colour::textDim, 0.0f,
                   0.0f, w, h, visage::Font::kCenter);
        });
    }
    keyMode_.set(
        {"Major", "Minor"}, sec.key.mode == Mode::major ? 0 : 1,
        [this, section, tonic = sec.key.tonic](int i) {
            const Mode mode = i == 0 ? Mode::major : Mode::minor;
            context_.edit([section, tonic, mode](Document& d) { d.setSectionKey(section, Key{tonic, mode}); });
        },
        "Mode");
    bars_.set(
        {"2", "4", "8"},
        sec.bars == 2   ? 0
        : sec.bars == 4 ? 1
        : sec.bars == 8 ? 2
                        : -1, // 1, 16 and other lengths from saved state light none
        [this, section](int i) {
            const int bars = i == 0 ? 2 : i == 1 ? 4 : 8;
            context_.edit([section, bars](Document& d) { d.setSectionBars(section, bars); });
        },
        "Section length", 26.0f);
    deriveFromA_.setVisible(section > 0);
    deriveFromA_.setOn(sec.deriveFromA);
    library_->sync(section);
}

void Inspector::drawSection(const Paint& p) {
    const int section = context_.sel.item.index;
    const auto& sec = context_.song().sections[static_cast<std::size_t>(section)];
    drawHeader(p, "SECTION " + sectionLetter(section), sec.name,
               keyName(sec.key) + " · " + std::to_string(sec.bars) + " bars");
    rowLabel(p, "Mode", 117.0f);
    rowLabel(p, "Length", 151.0f);
    const float progY = section > 0 ? 222.0f : 196.0f;
    p.spaced(upper("Progressions · " + keyShort(sec.key)), 9.5f, Weight::semibold, colour::textFaint, kPadX, progY,
             0.09f);
}

// ---------------------------------------------------------------------------------------------------------------

void Inspector::layoutChildren() {
    const auto& c = context_;
    switch (view_) {
    case View::chord: {
        place(chordLock_, c, kRight - 46.0f, 10.0f, 20.0f, 20.0f);
        place(chordMutate_, c, kRight - 22.0f, 10.0f, 20.0f, 20.0f);
        if (backToBridge_.isVisible())
            place(backToBridge_, c, kRight - 66.0f, 32.0f, 66.0f, 20.0f);
        for (std::size_t i = 0; i < chips_.size() && i < chipSlot_.size(); ++i) {
            const auto [ring, j] = chipSlot_[i];
            const float cx = kRingCX + slotX(ring, j) * kRingK;
            const float cy = kRingCY + slotY(ring, j) * kRingK;
            place(chips_[i], c, cx - kChipW * 0.5f, cy - kChipH * 0.5f, kChipW, kChipH);
        }
        const float vw2 = std::max(182.0f, std::max(voicingTop_.designWidth(), voicingBot_.designWidth()));
        place(voicingTop_, c, kRight - vw2, kChordRowsY, vw2, 22.0f);
        place(voicingBot_, c, kRight - vw2, kChordRowsY + 25.0f, vw2, 22.0f);
        const float sx = kRight - 74.0f;
        place(inversionDown_, c, sx + 2.0f, kChordRowsY + 54.0f + 3.0f, 22.0f, 20.0f);
        place(inversionUp_, c, sx + 50.0f, kChordRowsY + 54.0f + 3.0f, 22.0f, 20.0f);
        placeRight(level_, c, kChordRowsY + 86.0f);
        const float vw = std::ceil(textWidth("Off", 11.0f, Weight::semibold)) + 32.0f;
        place(voiceLead_, c, kRight - vw, kChordRowsY + 118.0f, vw, kRowH);
        if (!playedName_.empty()) {
            const float pw = playedWidth(played_.label());
            place(played_, c, kRight - pw, kCaptionY + 3.0f, pw, 20.0f);
        }
        break;
    }
    case View::part: {
        const bool hasOff = partOff_.isVisible();
        if (hasOff) {
            place(partOff_, c, kRight - 52.0f, 24.0f, 52.0f, 22.0f);
            place(partLock_, c, kRight - 80.0f, 24.0f, 22.0f, 22.0f);
        } else {
            place(partLock_, c, kRight - 22.0f, 24.0f, 22.0f, 22.0f);
        }
        place(styleCat_, c, kPadX, 54.0f, kContentW, 24.0f);
        for (std::size_t i = 0; i < styles_.size() && i < styleRects_.size(); ++i)
            place(styles_[i], c, styleRects_[i][0], styleRects_[i][1], styleRects_[i][2], 30.0f);
        float y = stylesBottom_ + 9.0f;
        place(*density_, c, kRight - 156.0f, y, 156.0f, kRowH);
        y += kRowH + 7.0f;
        placeRight(register_, c, y);
        y += kRowH + 7.0f;
        placeRight(rate_, c, y);
        y += kRowH + 7.0f;
        placeRight(amount_, c, y);
        y += kRowH + 7.0f;
        const float mw = 30.0f + textWidth("Mutate", 11.5f, Weight::semibold) + 12.0f;
        place(mutate_, c, kRight - mw, y, mw, kRowH);
        const int pins = context_.doc().pinCount(context_.focus, context_.sel.role);
        const float pinTextW = textWidth(std::to_string(pins) + " pinned here", 10.5f, Weight::medium);
        place(clearPins_, c, kPadX + pinTextW + 6.0f, y + 3.0f, 42.0f, 20.0f);
        y += kRowH + 8.0f + 14.0f;
        const float tw = (kContentW - 18.0f) / 4.0f;
        for (std::size_t i = 0; i < takes_.size(); ++i)
            place(takes_[i], c, kPadX + static_cast<float>(i) * (tw + 6.0f), y, tw, 42.0f);
        y += 42.0f + 8.0f;
        const float chW = 54.0f;
        place(partChannel_, c, kRight - chW, y + 1.0f, chW, kRowH - 2.0f);
        if (partRiff_.isVisible()) {
            place(partSmart_, c, kPadX, y + 1.0f, 114.0f, kRowH - 2.0f);
            place(partRiff_, c, kPadX + 120.0f, y + 1.0f, kRight - chW - 6.0f - (kPadX + 120.0f), kRowH - 2.0f);
        } else {
            place(partSmart_, c, kPadX, y + 1.0f, 134.0f, kRowH - 2.0f);
        }
        break;
    }
    case View::bridge: {
        place(bridgeMutate_, c, kRight - 22.0f, 10.0f, 20.0f, 20.0f);
        if (bridgeReset_.isVisible())
            place(bridgeReset_, c, kRight - 66.0f, 10.0f, 40.0f, 20.0f);
        place(routeCat_, c, kPadX, 112.0f, kContentW, 22.0f);
        place(*routeListView_, c, kPadX, 140.0f, kContentW + 6.0f, 154.0f);
        const float cellX0 = kPadX + 44.0f;
        const float cellW = (kContentW - 44.0f - 12.0f) / 4.0f;
        for (int r = 0; r < 4; ++r) {
            for (int q = 0; q < 4; ++q) {
                const std::size_t idx = static_cast<std::size_t>(r * 4 + q);
                if (idx < choreoCells_.size())
                    place(choreoCells_[idx], c, cellX0 + static_cast<float>(q) * (cellW + 4.0f),
                          328.0f + static_cast<float>(r) * 26.0f, cellW, 22.0f);
            }
        }
        place(dropBreath_, c, kPadX, 436.0f, 116.0f, 24.0f);
        placeRight(length_, c, 468.0f);
        break;
    }
    case View::section: {
        const float kw = (kContentW - 5.0f * 4.0f) / 6.0f;
        for (std::size_t i = 0; i < keys_.size(); ++i) {
            const float col = static_cast<float>(i % 6);
            const float row = static_cast<float>(i / 6);
            place(keys_[i], c, kPadX + col * (kw + 4.0f), 57.0f + row * 28.0f, kw, 24.0f);
        }
        placeRight(keyMode_, c, 117.0f);
        placeRight(bars_, c, 151.0f);
        const bool hasDna = deriveFromA_.isVisible();
        if (hasDna)
            place(deriveFromA_, c, kPadX, 182.0f, 110.0f, 22.0f);
        place(genProgression_, c, kRight - 76.0f, hasDna ? 208.0f : 182.0f, 76.0f, 20.0f);
        const float libY = hasDna ? 234.0f : 208.0f;
        place(*library_, c, kPadX, libY, kContentW + 6.0f, designHeight() - libY - 10.0f);
        break;
    }
    }
}

void Inspector::drawHeader(const Paint& p, const std::string& eyebrow, const std::string& title,
                           const std::string& note, unsigned swatch, float reserveRight) const {
    p.spaced(ellipsize(eyebrow, 9.5f, Weight::semibold, kContentW - 30.0f), 9.5f, Weight::semibold, colour::textFaint,
             kPadX, kTop + 9.0f, 0.09f);
    float x = kPadX;
    if (swatch != 0) {
        p.rect(swatch, x, 33.0f, 10.0f, 10.0f, 3.0f);
        x += 18.0f;
    }
    const float tw = textWidth(title, 18.0f, Weight::semibold);
    p.textAt(title, 18.0f, Weight::semibold, colour::text, x, 44.5f);
    if (!note.empty())
        p.textAt(ellipsize(note, 12.0f, Weight::semibold, kRight - (x + tw + 8.0f) - reserveRight), 12.0f,
                 Weight::semibold, colour::textDim, x + tw + 8.0f, 44.5f);
}

void Inspector::rowLabel(const Paint& p, const std::string& label, float y) const {
    p.text(label, 11.5f, Weight::semibold, colour::textDim, kPadX, y, 120.0f, kRowH);
}

void Inspector::draw(visage::Canvas& canvas) {
    const Paint p{canvas, context_.scale};
    chrome(p);
    switch (view_) {
    case View::chord:
        drawChord(p);
        break;
    case View::part:
        drawPart(p);
        break;
    case View::bridge:
        drawBridge(p);
        break;
    case View::section:
        drawSection(p);
        break;
    }
}

} // namespace lg::ui
