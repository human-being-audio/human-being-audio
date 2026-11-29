// SPDX-License-Identifier: AGPL-3.0-or-later
#include "timeline.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace lg::ui {

namespace {
constexpr float kTop = 8.0f;
constexpr float kHeadX = 8.0f;
constexpr float kHeadW = 128.0f;
constexpr float kGridX = 144.0f;
constexpr float kGridW = 760.0f;
constexpr float kRowGap = 5.0f;
constexpr float kRulerH = 20.0f;
constexpr float kHarmonyH = 94.0f;
constexpr float kStutterH = 38.0f;

constexpr std::array<Role, 4> kLaneRoles{Role::melody, Role::chords, Role::arp, Role::bass};
constexpr std::array<float, 4> kLaneH{76.0f, 100.0f, 56.0f, 64.0f};

constexpr float rowY(int row) {
    // 0 ruler, 1 harmony, 2..5 lanes, 6 groove
    float y = kTop;
    const float heights[] = {kRulerH, kHarmonyH, kLaneH[0], kLaneH[1], kLaneH[2], kLaneH[3], kStutterH};
    for (int i = 0; i < row; ++i)
        y += heights[i] + kRowGap;
    return y;
}

constexpr unsigned kHeaderHover = 0xff141a22;
constexpr unsigned kHeaderSelected = 0xff18202a;
constexpr unsigned kSmallButton = 0xff1a222c;
constexpr unsigned kSmallButtonHover = 0xff24303c;
constexpr unsigned kDotBar = 0xff3b4a5a;
constexpr unsigned kDotBeat = 0xff26313e;

float shortestHue(float from, float to, float t) {
    const float delta = std::fmod(to - from + 540.0f, 360.0f) - 180.0f;
    return from + delta * t;
}

visage::Gradient filmGradient() {
    return visage::Gradient(colour::oklch(0.8f, 0.13f, 200.0f), colour::oklch(0.8f, 0.13f, 300.0f),
                            colour::oklch(0.85f, 0.12f, 60.0f), colour::oklch(0.8f, 0.13f, 150.0f));
}

std::string styleText(const Song& song, Role role) {
    const auto& part = song.part(role);
    const auto names = styleNames(role);
    std::string text = part.style >= 0 && static_cast<std::size_t>(part.style) < names.size()
                           ? std::string(names[static_cast<std::size_t>(part.style)])
                           : std::string();
    if (part.rate != 1.0f && rateApplies(role, part.style))
        text += part.rate > 1.0f ? " · 2×" : " · ½×";
    return text;
}

std::string grooveScopeLabel(std::uint8_t mask) {
    if ((mask & 0x0Fu) == 0x0Fu)
        return "ALL";
    if ((mask & 0x0Fu) == 0u)
        return "OFF";
    std::string s;
    constexpr std::array<std::pair<Role, char>, 4> kLetters{
        {{Role::melody, 'M'}, {Role::chords, 'C'}, {Role::arp, 'A'}, {Role::bass, 'B'}}};
    for (const auto& [r, ch] : kLetters) {
        if ((mask & (1u << static_cast<unsigned>(r))) != 0u) {
            if (!s.empty())
                s += ' ';
            s += ch;
        }
    }
    return s;
}

int voiceMotion(const Pattern& pattern) {
    int motion = 0;
    const auto& spans = pattern.spans;
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const auto& a = spans[i].voicing;
        const auto& b = spans[(i + 1) % spans.size()].voicing;
        if (a.size() == b.size()) {
            for (std::size_t k = 0; k < a.size(); ++k)
                motion += std::abs(a[k] - b[k]);
        } else {
            motion += 4;
        }
    }
    return motion;
}
} // namespace

RollRange rollRange(const Pattern& pattern, Role role, float height) {
    RollRange r;
    bool any = false;
    int lo = 127;
    int hi = 0;
    for (const auto& n : pattern.notes) {
        if (n.role != role)
            continue;
        any = true;
        lo = std::min(lo, n.pitch);
        hi = std::max(hi, n.pitch);
    }
    if (any) {
        r.lo = lo - 1;
        r.hi = hi + 1;
    }
    const int minSpan = role == Role::bass ? 16 : 14;
    if (r.hi - r.lo < minSpan) {
        const float c = static_cast<float>(r.hi + r.lo) * 0.5f;
        r.lo = static_cast<int>(std::floor(c - static_cast<float>(minSpan) * 0.5f));
        r.hi = r.lo + minSpan;
    }
    const float rows = static_cast<float>(r.hi - r.lo + 1);
    r.rowH = std::min(7.0f, (height - 8.0f) / rows);
    r.top = (height - r.rowH * rows) * 0.5f;
    return r;
}

// ---------------------------------------------------------------------------------------------------------------
// Draggable / clickable compact feel pill (Swing % / Humanize %) in the Groove header.

class Timeline::FeelPill final : public visage::Frame {
  public:
    FeelPill(Context& context, std::string prefix, float maxVal, unsigned accent, std::function<float()> getter,
             std::function<void(float, bool)> setter, std::string tip)
        : context_(context), prefix_(std::move(prefix)), maxVal_(maxVal), accent_(accent), getter_(std::move(getter)),
          setter_(std::move(setter)), tip_(std::move(tip)) {
        setAcceptsKeystrokes(true);
    }

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        const float v = getter_();
        const bool active = v > 0.005f;
        const float frac = std::clamp(v / std::max(0.01f, maxVal_), 0.0f, 1.0f);
        const unsigned fill = active ? colour::mix(kSmallButton, accent_, dragging_ || hovered_ ? 0.24f : 0.15f)
                                     : (hovered_ ? kSmallButtonHover : kSmallButton);
        p.rect(fill, 0.0f, 0.0f, w, h, 4.0f);
        if (active)
            p.rect(colour::withAlpha(accent_, 0.35f), 1.0f, h - 2.5f, std::max(2.0f, (w - 2.0f) * frac), 1.5f, 1.0f);
        p.border(dragging_ || active ? colour::withAlpha(accent_, hovered_ ? 0.8f : 0.45f)
                                     : (hovered_ ? colour::hoverEdge : colour::edge),
                 0.0f, 0.0f, w, h, 4.0f);
        const int pct = static_cast<int>(std::lround(v * 100.0f));
        const std::string label = prefix_ + " " + std::to_string(pct) + "%";
        p.text(label, 9.0f, Weight::semibold, active || hovered_ ? colour::text : colour::textDim, 0.0f, 0.0f, w, h,
               visage::Font::kCenter);
    }

    void mouseEnter(const visage::MouseEvent&) override {
        hovered_ = true;
        setCursorStyle(visage::MouseCursor::HorizontalResize);
        const auto pos = positionInWindow();
        const float inv = 1.0f / context_.scale;
        context_.showTooltip(this, tip_, (pos.x + width() * 0.5f) * inv, pos.y * inv, (pos.y + height()) * inv);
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
            setter_(0.0f, true);
            context_.changed();
            redraw();
            return;
        }
        dragging_ = true;
        moved_ = false;
        startX_ = e.position.x;
        startVal_ = getter_();
        gestureStarted_ = false;
        setCursorStyle(visage::MouseCursor::HorizontalResize);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!dragging_)
            return;
        const float dx = (e.position.x - startX_) / context_.scale;
        if (std::abs(dx) > 3.0f)
            moved_ = true;
        if (!moved_)
            return;
        const float next = std::clamp(startVal_ + dx * (maxVal_ / 90.0f), 0.0f, maxVal_);
        setter_(next, !gestureStarted_);
        gestureStarted_ = true;
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        const bool wasDrag = moved_;
        dragging_ = false;
        moved_ = false;
        setCursorStyle(localBounds().contains(e.position) ? visage::MouseCursor::HorizontalResize
                                                          : visage::MouseCursor::Arrow);
        if (!wasDrag) {
            // Quick click steps through musical presets cleanly.
            const float cur = getter_();
            const float step = maxVal_ * 0.30f;
            const float next = cur >= maxVal_ * 0.80f ? 0.0f : std::min(maxVal_, cur + step);
            setter_(next, true);
        }
        context_.changed();
        redraw();
    }

  private:
    Context& context_;
    std::string prefix_;
    float maxVal_ = 1.0f;
    unsigned accent_ = 0;
    std::function<float()> getter_;
    std::function<void(float, bool)> setter_;
    std::string tip_;
    bool hovered_ = false;
    bool dragging_ = false;
    bool moved_ = false;
    bool gestureStarted_ = false;
    float startX_ = 0.0f;
    float startVal_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------
// Harmony lane: key band, tension curve, draggable chord boundaries, and one control per chord.

class Timeline::HarmonyView final : public visage::Frame {
  public:
    explicit HarmonyView(Context& context) : context_(context), blocks_(context, *this) {}

    void sync() {
        auto& pattern = context_.doc().pattern(context_.focus);
        const std::size_t n = pattern.spans.size();
        blocks_.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const int index = static_cast<int>(i);
            auto& block = blocks_[i];
            block.setup(Control::Look::custom, chordName(pattern.spans[i].chord), {});
            block.setAccessibleName("Chord " + chordName(pattern.spans[i].chord) + ", " +
                                    pattern.spans[i].analysis.numeral);
            block.setTooltip(
                context_.focus.isBridge()
                    ? "Click to edit bridge chord in Constellation · Right-click to mutate/reset · Scroll to invert"
                    : "Click to inspect · Double-click to split · Right-click to lock/mutate · Scroll to invert");
            block.onClick = [this, index](const visage::MouseEvent* e) {
                if (e != nullptr && e->repeatClickCount() >= 2 && !context_.focus.isBridge()) {
                    const int sec = context_.focus.index;
                    context_.edit([sec, index](Document& d) { d.splitChord(sec, index); });
                    return;
                }
                choose(index);
            };
            block.onRightClick = [this, index] { showChordMenu(index); };
            block.onWheel = [this, index](const visage::MouseEvent& e) { return wheel(index, e); };
            block.setPainter([this, index](const Paint& p, const Control& c) { paintBlock(p, c, index); });
        }

        // Resize seam handles between adjacent chords in a section.
        const std::size_t seamCount = (!context_.focus.isBridge() && n > 1) ? n - 1 : 0;
        while (seams_.size() < seamCount) {
            auto s = std::make_unique<SeamHandle>(*this);
            addChild(s.get());
            s->setOnTop(true);
            seams_.push_back(std::move(s));
        }
        for (std::size_t i = 0; i < seams_.size(); ++i) {
            seams_[i]->setIndex(static_cast<int>(i));
            seams_[i]->setVisible(i < seamCount);
        }

        layoutBlocks();
        redrawAll();
    }

    // A chord click: selects that chord (works for BOTH sections AND bridges!) and auditions it while stopped.
    void choose(int span) {
        auto& c = context_;
        c.selectChord(c.focus, span);
        c.follow = false;
        if (!c.model.telemetry().playing)
            c.model.auditionChord(c.focus, span);
    }

    void resized() override { layoutBlocks(); }

    void mouseMove(const visage::MouseEvent& e) override {
        if (!context_.lens || context_.focus.isBridge()) {
            clearTensionHover();
            return;
        }
        const int knot = tensionKnotAt(e.position);
        if (knot != hoverKnot_) {
            hoverKnot_ = knot;
            setCursorStyle(knot >= 0 ? visage::MouseCursor::VerticalResize : visage::MouseCursor::Arrow);
            if (knot >= 0) {
                const auto& pat = context_.doc().pattern(context_.focus);
                const int pct =
                    static_cast<int>(std::lround(pat.spans[static_cast<std::size_t>(knot)].tension * 100.0f));
                const auto pos = positionInWindow();
                const float inv = 1.0f / context_.scale;
                context_.showTooltip(this, "Drag Tension knot up/down to solve chord (" + std::to_string(pct) + "%)",
                                     (pos.x + e.position.x) * inv, pos.y * inv, (pos.y + 30.0f) * inv);
            } else {
                context_.clearTooltip(this);
            }
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (dragKnot_ < 0)
            clearTensionHover();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup() || !context_.lens || context_.focus.isBridge())
            return;
        const int knot = tensionKnotAt(e.position);
        if (knot < 0)
            return;
        dragKnot_ = knot;
        dragStarted_ = false;
        context_.clearTooltip(this);
        setCursorStyle(visage::MouseCursor::VerticalResize);
        applyTensionDrag(e.position.y);
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragKnot_ < 0)
            return;
        applyTensionDrag(e.position.y);
        redraw();
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (dragKnot_ < 0)
            return;
        const int knot = dragKnot_;
        dragKnot_ = -1;
        setCursorStyle(tensionKnotAt(e.position) >= 0 ? visage::MouseCursor::VerticalResize
                                                      : visage::MouseCursor::Arrow);
        context_.changed();
        if (!context_.model.telemetry().playing)
            context_.model.auditionChord(context_.focus, knot);
        redraw();
    }

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        p.rect(colour::cell, 0.0f, 0.0f, w, h, 8.0f);
        auto& pattern = context_.doc().pattern(context_.focus);
        const float ha = keyHue(pattern.key);
        const float hb = pattern.bridge ? keyHue(pattern.toKey) : ha;
        p.clipped(0.0f, 0.0f, w, 4.0f, [&] {
            p.hgrad(colour::oklch(0.72f, 0.15f, ha), colour::oklch(0.78f, 0.14f, hb), 0.0f, 0.0f, w, h, 8.0f);
        });
        if (context_.song().harmonyLocked)
            p.rect(colour::withAlpha(colour::gold(), 0.75f), 0.0f, 4.0f, w, 1.5f);
        if (!context_.lens || pattern.spans.empty())
            return;
        const float stepW = w / static_cast<float>(std::max(1, pattern.totalSteps()));
        std::vector<visage::Point> points;
        for (const auto& span : pattern.spans) {
            const float x = span.start * stepW + span.dur * stepW * 0.5f;
            points.push_back({x, 28.0f - std::clamp(span.tension, 0.0f, 1.0f) * 20.0f});
        }
        visage::Path curve;
        curve.moveTo(0.0f, points[0].y);
        curve.lineTo(points[0].x, points[0].y);
        for (std::size_t i = 1; i < points.size(); ++i) {
            const float mx = (points[i - 1].x + points[i].x) * 0.5f;
            curve.bezierTo(mx, points[i - 1].y, mx, points[i].y, points[i].x, points[i].y);
        }
        curve.lineTo(w, points.back().y);
        // Subtle GPU outer glow + crisp primary Tension curve
        p.stroke(curve, colour::withAlpha(colour::role(Role::chords), 0.22f), 3.6f);
        p.stroke(curve, colour::withAlpha(colour::focusRing, 0.72f), 1.4f);
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& pt = points[i];
            const bool active = static_cast<int>(i) == dragKnot_ || static_cast<int>(i) == hoverKnot_;
            if (active) {
                p.circle(colour::withAlpha(colour::role(Role::chords), 0.34f), pt.x, pt.y, 7.5f);
                p.circle(colour::role(Role::chords), pt.x, pt.y, 4.0f);
                p.circle(colour::white, pt.x, pt.y, 1.8f);
            } else {
                p.circle(colour::withAlpha(colour::role(Role::chords), 0.22f), pt.x, pt.y, 4.6f);
                p.circle(colour::focusRing, pt.x, pt.y, 2.7f);
            }
        }
        const std::string tag = dragKnot_ >= 0
                                    ? "TENSION " +
                                          std::to_string(static_cast<int>(std::lround(
                                              pattern.spans[static_cast<std::size_t>(dragKnot_)].tension * 100.0f))) +
                                          "%"
                                    : (context_.focus.isBridge() ? "TENSION" : "TENSION · DRAG");
        const float lw = spacedWidth(tag, 7.8f, Weight::semibold, 0.08f);
        const float pillW = lw + 10.0f;
        const float pillH = 12.0f;
        const float pillX = w - 6.0f - pillW;
        const float pillY = points.back().y < 18.0f ? 18.5f : 6.0f;
        p.rect(colour::withAlpha(colour::panel, 0.90f), pillX, pillY, pillW, pillH, 4.0f);
        p.border(colour::withAlpha(dragKnot_ >= 0 ? colour::role(Role::chords) : colour::edge, 0.70f), pillX, pillY,
                 pillW, pillH, 4.0f);
        p.spaced(tag, 7.8f, Weight::semibold, dragKnot_ >= 0 ? colour::role(Role::chords) : colour::textDim,
                 pillX + 5.0f, pillY + 8.6f, 0.08f);
    }

  private:
    void clearTensionHover() {
        if (hoverKnot_ >= 0) {
            hoverKnot_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            context_.clearTooltip(this);
            redraw();
        }
    }

    int tensionKnotAt(visage::Point pos) const {
        const float mx = pos.x / context_.scale;
        const float my = pos.y / context_.scale;
        if (my < 0.0f || my > 31.5f)
            return -1;
        auto& pattern = context_.doc().pattern(context_.focus);
        if (pattern.spans.empty())
            return -1;
        const float w = width() / context_.scale;
        const float stepW = w / static_cast<float>(std::max(1, pattern.totalSteps()));
        int best = -1;
        float bestDist = 22.0f;
        for (std::size_t i = 0; i < pattern.spans.size(); ++i) {
            const auto& sp = pattern.spans[i];
            const float kx = sp.start * stepW + sp.dur * stepW * 0.5f;
            const float ky = 28.0f - std::clamp(sp.tension, 0.0f, 1.0f) * 20.0f;
            const float d = std::hypot(mx - kx, my - ky);
            if (d < bestDist) {
                bestDist = d;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    void applyTensionDrag(float yPx) {
        if (dragKnot_ < 0 || context_.focus.isBridge())
            return;
        const float my = yPx / context_.scale;
        const float targetT = std::clamp((28.0f - my) / 20.0f, 0.05f, 0.96f);
        const int sec = context_.focus.index;
        const int idx = dragKnot_;
        const bool first = !dragStarted_;
        context_.model.editLive(
            [sec, idx, targetT, first](Document& d) { d.setChordTension(sec, idx, targetT, first); });
        dragStarted_ = true;
        context_.changed();
    }
    class SeamHandle final : public visage::Frame {
      public:
        explicit SeamHandle(HarmonyView& owner) : owner_(owner) {}
        void setIndex(int i) { leftIndex_ = i; }

        void draw(visage::Canvas& canvas) override {
            if (!hovered_ && !dragging_)
                return;
            const Paint p{canvas, owner_.context_.scale};
            const float w = width() / p.s;
            const float h = height() / p.s;
            p.rect(colour::withAlpha(colour::focusRing, dragging_ ? 0.85f : 0.45f), w * 0.5f - 1.0f, 6.0f, 2.0f,
                   h - 12.0f, 1.0f);
        }
        void mouseEnter(const visage::MouseEvent&) override {
            hovered_ = true;
            setCursorStyle(visage::MouseCursor::HorizontalResize);
            const auto pos = positionInWindow();
            const float inv = 1.0f / owner_.context_.scale;
            owner_.context_.showTooltip(this, "Drag to resize chord length in beats", (pos.x + width() * 0.5f) * inv,
                                        pos.y * inv, (pos.y + height()) * inv);
            redraw();
        }
        void mouseExit(const visage::MouseEvent&) override {
            hovered_ = false;
            if (!dragging_)
                setCursorStyle(visage::MouseCursor::Arrow);
            owner_.context_.clearTooltip(this);
            redraw();
        }
        void mouseDown(const visage::MouseEvent& e) override {
            if (e.shouldTriggerPopup() || owner_.context_.focus.isBridge())
                return;
            owner_.context_.clearTooltip(this);
            dragging_ = true;
            gestureStarted_ = false;
            const int secIdx = owner_.context_.focus.index;
            const auto& chords = owner_.context_.song().sections[static_cast<std::size_t>(secIdx)].chords;
            if (leftIndex_ >= 0 && leftIndex_ + 1 < static_cast<int>(chords.size())) {
                startWindowX_ = e.window_position.x;
                startLeftBeats_ = chords[static_cast<std::size_t>(leftIndex_)].beats;
            }
            setCursorStyle(visage::MouseCursor::HorizontalResize);
            redraw();
        }
        void mouseDrag(const visage::MouseEvent& e) override {
            if (!dragging_ || owner_.context_.focus.isBridge())
                return;
            const int secIdx = owner_.context_.focus.index;
            const float totalBeats = static_cast<float>(
                std::max(1, owner_.context_.song().sections[static_cast<std::size_t>(secIdx)].bars) * 4);
            const float pxPerBeat = std::max(1.0f, owner_.width()) / totalBeats;
            const float deltaBeats = (e.window_position.x - startWindowX_) / pxPerBeat;
            const int li = leftIndex_;
            const float targetBeats = startLeftBeats_ + deltaBeats;
            const bool first = !gestureStarted_;
            owner_.context_.model.editLive([secIdx, li, targetBeats, first](Document& d) {
                d.resizeChordBoundary(secIdx, li, targetBeats, first);
            });
            gestureStarted_ = true;
            owner_.context_.changed();
        }
        void mouseUp(const visage::MouseEvent& e) override {
            dragging_ = false;
            setCursorStyle(localBounds().contains(e.position) ? visage::MouseCursor::HorizontalResize
                                                              : visage::MouseCursor::Arrow);
            owner_.context_.changed();
            redraw();
        }

      private:
        HarmonyView& owner_;
        int leftIndex_ = 0;
        bool hovered_ = false;
        bool dragging_ = false;
        bool gestureStarted_ = false;
        float startWindowX_ = 0.0f;
        float startLeftBeats_ = 4.0f;
    };

    void showChordMenu(int index) {
        const ItemRef item = context_.focus;
        if (item.isBridge()) {
            const int bIdx = item.index;
            const auto& pat = context_.doc().pattern(item);
            if (index < 0 || index >= static_cast<int>(pat.spans.size()))
                return;
            const auto& c = pat.spans[static_cast<std::size_t>(index)].chord;
            const bool hasCustom = !context_.song().bridges[static_cast<std::size_t>(bIdx)].customChords.empty();
            visage::PopupMenu menu;
            menu.addOption(1, c.locked ? "Unlock chord (" + chordName(c) + ")" : "Lock chord (" + chordName(c) + ")");
            menu.addOption(2, "Mutate this bridge chord");
            menu.addOption(3, "Mutate all bridge chords");
            if (hasCustom) {
                menu.addBreak();
                menu.addOption(4, "Reset bridge to route chords");
            }
            menu.addBreak();
            menu.addOption(5, "Open Bridge Studio (choreography & routes)");
            menu.onSelection() = [this, item, bIdx, index](int id) {
                if (id == 1)
                    context_.edit([item, index](Document& d) { d.toggleItemChordLock(item, index); });
                else if (id == 2) {
                    context_.edit([item, index](Document& d) { d.mutateItemChord(item, index); });
                    if (!context_.model.telemetry().playing)
                        context_.model.auditionChord(item, index);
                } else if (id == 3)
                    context_.edit([bIdx](Document& d) { d.mutateBridgeChords(bIdx); });
                else if (id == 4)
                    context_.edit([bIdx](Document& d) { d.resetBridgeChords(bIdx); });
                else if (id == 5)
                    context_.focusOn(item);
            };
            menu.show(&blocks_[static_cast<std::size_t>(index)]);
            return;
        }
        const int section = context_.focus.index;
        const auto& sec = context_.song().sections[static_cast<std::size_t>(section)];
        if (index < 0 || index >= static_cast<int>(sec.chords.size()))
            return;
        const auto& c = sec.chords[static_cast<std::size_t>(index)];
        const bool anyLocked =
            std::any_of(sec.chords.begin(), sec.chords.end(), [](const Chord& x) { return x.locked; });
        visage::PopupMenu menu;
        menu.addOption(1, c.locked ? "Unlock chord (" + chordName(c) + ")" : "Lock chord (" + chordName(c) + ")");
        menu.addOption(2, "Mutate this chord");
        menu.addBreak();
        menu.addOption(3, "Split chord in half").enable(c.beats >= 2.0f && sec.chords.size() < 16);
        menu.addOption(4, "Merge with next chord").enable(index + 1 < static_cast<int>(sec.chords.size()));
        if (anyLocked) {
            menu.addBreak();
            menu.addOption(5, "Unlock all chords in section");
        }
        menu.onSelection() = [this, section, index](int id) {
            if (id == 1)
                context_.edit([section, index](Document& d) { d.toggleChordLock(section, index); });
            else if (id == 2) {
                context_.edit([section, index](Document& d) { d.mutateChord(section, index); });
                if (!context_.model.telemetry().playing)
                    context_.model.auditionChord(ItemRef::section(section), index);
            } else if (id == 3)
                context_.edit([section, index](Document& d) { d.splitChord(section, index); });
            else if (id == 4)
                context_.edit([section, index](Document& d) { d.mergeChordWithNext(section, index); });
            else if (id == 5)
                context_.edit([section](Document& d) {
                    const int n = static_cast<int>(d.song().sections[static_cast<std::size_t>(section)].chords.size());
                    for (int k = 0; k < n; ++k)
                        if (d.song()
                                .sections[static_cast<std::size_t>(section)]
                                .chords[static_cast<std::size_t>(k)]
                                .locked)
                            d.toggleChordLock(section, k);
                });
        };
        menu.show(&blocks_[static_cast<std::size_t>(index)]);
    }

    void layoutBlocks() {
        auto& pattern = context_.doc().pattern(context_.focus);
        const float w = width() / context_.scale;
        const float h = height() / context_.scale;
        const float stepW = w / static_cast<float>(std::max(1, pattern.totalSteps()));
        for (std::size_t i = 0; i < blocks_.size() && i < pattern.spans.size(); ++i) {
            const auto& span = pattern.spans[i];
            const float x = span.start * stepW;
            const float bw = span.dur * stepW;
            place(blocks_[i], context_, x + 2.0f, 32.0f, std::max(4.0f, bw - 4.0f), h - 36.0f);
            if (!context_.focus.isBridge() && i < seams_.size() && i + 1 < pattern.spans.size()) {
                const float seamX = (span.start + span.dur) * stepW;
                place(*seams_[i], context_, seamX - 4.0f, 32.0f, 8.0f, h - 36.0f);
            }
        }
    }

    bool wheel(int span, const visage::MouseEvent& e) {
        auto& c = context_;
        if (c.sel.kind != SelKind::chord || c.sel.item != c.focus || c.sel.chord != span || e.wheel_delta_y == 0.0f)
            return false;
        wheelAccumulator_ += e.wheel_delta_y;
        if (std::abs(wheelAccumulator_) < 1.0f)
            return true;
        const int direction = wheelAccumulator_ > 0.0f ? 1 : -1;
        wheelAccumulator_ = 0.0f;
        const ItemRef item = c.focus;
        c.edit([item, span, direction](Document& d) { d.stepItemInversion(item, span, direction); });
        return true;
    }

    void paintBlock(const Paint& p, const Control& c, int index) const {
        auto& pattern = context_.doc().pattern(context_.focus);
        if (index >= static_cast<int>(pattern.spans.size()))
            return;
        const auto& span = pattern.spans[static_cast<std::size_t>(index)];
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const float ha = keyHue(pattern.key);
        const float frac = (span.start + span.dur * 0.5f) / static_cast<float>(std::max(1, pattern.totalSteps()));
        const float hue = pattern.bridge ? shortestHue(ha, keyHue(pattern.toKey), frac) : ha;
        const auto& sel = context_.sel;
        const bool selected = sel.kind == SelKind::chord && sel.item == context_.focus && sel.chord == index;
        const bool locked = span.chord.locked;

        p.rect(colour::mix(colour::cell, colour::oklch(0.6f, 0.12f, hue),
                           selected ? 0.34f : (c.hovered() ? 0.24f : 0.17f)),
               0.0f, 0.0f, w, h, 7.0f);
        if (selected)
            p.border(colour::text, 0.0f, 0.0f, w, h, 7.0f, 1.5f);
        else if (locked)
            p.border(colour::withAlpha(colour::gold(), 0.72f), 0.0f, 0.0f, w, h, 7.0f, 1.2f);
        else
            p.border(colour::oklch(0.72f, 0.13f, hue, 0.45f), 0.0f, 0.0f, w, h, 7.0f, 1.0f);
        if (!span.analysis.diatonic && w > 18.0f)
            p.hgrad(filmGradient(), 7.0f, 0.0f, w - 14.0f, 2.0f, 1.0f);

        const float full = w + 4.0f;
        const float size = full < 70.0f ? 11.0f : full < 110.0f ? 13.0f : 15.0f;
        const float rightPad = locked ? 20.0f : 12.0f;
        p.textAt(ellipsize(chordName(span.chord), size, Weight::semibold, std::max(12.0f, w - rightPad)), size,
                 Weight::semibold, colour::text, 8.0f, 23.0f);
        if (locked && w > 28.0f)
            p.lockIcon(colour::gold(), w - 11.0f, 12.0f, 10.0f, true);
        if (!context_.lens)
            return;
        p.textAt(ellipsize(numeralText(pattern, span), 10.5f, Weight::medium, w - 12.0f), 10.5f, Weight::medium,
                 colour::textDim, 8.0f, 40.0f);
        if (full > 64.0f) {
            const std::string word = span.pivot ? "PIVOT" : std::string(functionWord(span.analysis.function));
            p.spaced(word, 8.5f, Weight::semibold, span.pivot ? colour::gold() : colour::textFaint, 8.0f, h - 6.0f,
                     0.1f);
        }
    }

    Context& context_;
    ControlPool blocks_;
    std::vector<std::unique_ptr<SeamHandle>> seams_;
    float wheelAccumulator_ = 0.0f;
    int hoverKnot_ = -1;
    int dragKnot_ = -1;
    bool dragStarted_ = false;
};

// ---------------------------------------------------------------------------------------------------------------
// A part's roll: notes coloured by role, velocity as opacity, pins outlined, right-click per-bar mutate/pin.

class Timeline::LaneView final : public visage::Frame {
  public:
    LaneView(Context& context, Role role, HarmonyView& harmony) : context_(context), role_(role), harmony_(harmony) {}

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        p.rect(colour::cell, 0.0f, 0.0f, w, h, 8.0f);
        auto& pattern = context_.doc().pattern(context_.focus);
        const int total = std::max(1, pattern.totalSteps());
        const float stepW = w / static_cast<float>(total);

        // 1. Ghost Chord Harmony Bands: subtle vertical harmonic columns so every lane reads chord structure at a
        // glance.
        if (context_.lens && !pattern.spans.empty()) {
            const float ha = keyHue(pattern.key);
            const float hb = pattern.bridge ? keyHue(pattern.toKey) : ha;
            for (std::size_t si = 0; si < pattern.spans.size(); ++si) {
                const auto& sp = pattern.spans[si];
                const float bx = sp.start * stepW;
                const float bw = sp.dur * stepW;
                const float frac = (sp.start + sp.dur * 0.5f) / static_cast<float>(total);
                const float hue = pattern.bridge ? shortestHue(ha, hb, frac) : ha;
                const float bandAlpha = (si % 2 == 0) ? 0.030f : 0.055f;
                p.rect(colour::oklch(0.66f, 0.12f, hue, bandAlpha), bx, 1.0f, bw, h - 2.0f);
                if (si > 0)
                    p.rect(colour::oklch(0.72f, 0.11f, hue, 0.14f), bx - 0.5f, 2.0f, 1.0f, h - 4.0f);
            }
        }

        // 2. Bar & beat grid
        for (int st = 4; st < total; st += 4)
            p.rect(st % kStepsPerBar == 0 ? colour::gridBar : colour::gridBeat, static_cast<float>(st) * stepW - 0.5f,
                   0.0f, 1.0f, h);

        // 3. Groove Drop Pocket Slice: show muted/rested pocket cutouts directly across affected lanes!
        if (context_.song().grooveAffects(role_) && !pattern.cells.empty()) {
            for (const auto& [st, cell] : pattern.cells) {
                if (cell == Stutter::gate && st >= 0 && st < total) {
                    p.rect(colour::withAlpha(colour::hot, 0.10f), static_cast<float>(st) * stepW, 1.0f, stepW,
                           h - 2.0f);
                    p.rect(colour::withAlpha(colour::hot, 0.30f), static_cast<float>(st) * stepW, 1.0f, stepW, 1.5f);
                }
            }
        }

        // Subtle gold lock stripe along the top edge when this part is locked as an anchor.
        if (context_.song().part(role_).locked)
            p.rect(colour::withAlpha(colour::gold(), 0.55f), 8.0f, 0.5f, w - 16.0f, 1.5f, 1.0f);

        // Subtle pencil border cue on Melody lane when Contour Pencil is armed!
        if (role_ == Role::melody && context_.contourPencil)
            p.border(colour::withAlpha(colour::gold(), 0.50f), 0.5f, 0.5f, w - 1.0f, h - 1.0f, 8.0f, 1.0f);

        const RollRange range = rollRange(pattern, role_, h);
        const float half = range.rowH * 0.5f;

        const bool audible = roleAudible(context_.song(), role_);
        const float dim = audible ? 1.0f : 0.28f;

        // 4. Voice-Leading Motion-Heat Ribbons (Chords lane): gold = common tone, cyan = step, violet = 3rd, silver =
        // leap
        if (role_ == Role::chords && pattern.spans.size() > 1) {
            const auto& spans = pattern.spans;
            for (std::size_t i = 0; i < spans.size(); ++i) {
                const auto& a = spans[i];
                const auto& b = spans[(i + 1) % spans.size()];
                if (a.voicing.size() != b.voicing.size())
                    continue;
                const bool wrap = i + 1 == spans.size();
                const float x1 = (a.start + a.dur) * stepW - 6.0f;
                const float x2 = wrap ? w : b.start * stepW + 6.0f;
                const float hx = a.start * stepW;
                for (std::size_t k = 0; k < a.voicing.size(); ++k) {
                    const int delta = std::abs(a.voicing[k] - b.voicing[k]);
                    const bool same = delta == 0;
                    const float y1 = range.y(a.voicing[k]) + half;
                    const float y2 = range.y(b.voicing[k]) + half;
                    visage::Path path;
                    path.moveTo(hx, y1);
                    path.lineTo(x1, y1);
                    path.bezierTo(x1 + 10.0f, y1, x2 - 10.0f, y2, x2, y2);
                    std::vector<float> dash;
                    if (wrap)
                        dash = {3.0f, 3.0f};
                    unsigned ribbonCol = colour::withAlpha(colour::quiet, 0.65f * dim);
                    float thickness = 1.0f;
                    if (same) {
                        ribbonCol = colour::withAlpha(colour::gold(), 0.85f * dim);
                        thickness = 1.7f;
                        p.stroke(path, colour::withAlpha(colour::gold(), 0.20f * dim), 4.0f, dash);
                    } else if (delta <= 2) {
                        ribbonCol = colour::withAlpha(colour::role(Role::chords), 0.72f * dim);
                        thickness = 1.35f;
                    } else if (delta <= 4) {
                        ribbonCol = colour::withAlpha(colour::bridgeAccent(), 0.62f * dim);
                        thickness = 1.15f;
                    }
                    p.stroke(path, ribbonCol, thickness, dash);
                }
            }
        }

        // 5. Notes with 60fps Playhead Impact SDF Blooms + Velocity Luminance
        const auto& tele = context_.model.telemetry();
        const bool liveHere = tele.playing && tele.performance.item == context_.focus && audible;
        const float playStep = liveHere ? tele.stepInItem : -10.0f;

        const unsigned ink = colour::role(role_);
        const float noteH = std::max(2.0f, range.rowH - 1.0f);
        for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
            const auto& n = pattern.notes[i];
            if (n.role != role_)
                continue;
            const float x = n.start * stepW;
            const float nw = std::max(2.0f, n.dur * stepW - 1.0f);
            const float y = range.y(n.pitch);

            float bloom = 0.0f;
            if (liveHere) {
                const float since = playStep - n.start;
                if (since >= 0.0f && since <= std::max(1.35f, n.dur)) {
                    const float impact = since < 1.35f ? (1.0f - since / 1.35f) : 0.0f;
                    const float sustainGlow = (since <= n.dur) ? 0.35f : 0.0f;
                    bloom = std::max(impact, sustainGlow);
                }
            }
            if (bloom > 0.02f) {
                // Multi-pass Visage GPU SDF luminance halo!
                p.rect(colour::withAlpha(ink, 0.22f * bloom), x - 3.5f, y - 3.0f, nw + 7.0f, noteH + 6.0f, 4.0f);
                p.rect(colour::withAlpha(ink, 0.42f * bloom), x - 1.6f, y - 1.4f, nw + 3.2f, noteH + 2.8f, 2.5f);
            }
            const float velAlpha = (0.46f + std::clamp(n.velocity, 0.0f, 1.0f) * 0.54f) * dim;
            const unsigned bodyCol = bloom > 0.1f ? colour::mix(ink, colour::white, 0.38f * bloom) : ink;
            p.rect(colour::withAlpha(bodyCol, std::min(1.0f, velAlpha + 0.25f * bloom)), x, y, nw, noteH, 1.5f);
            if ((n.flags & kNotePinned) != 0)
                p.border(colour::withAlpha(colour::white, dim), x - 0.6f, y - 0.6f, nw + 1.2f, noteH + 1.2f, 2.0f,
                         1.2f);
            else if (static_cast<int>(i) == hover_)
                p.border(colour::withAlpha(colour::white, 0.65f), x - 0.6f, y - 0.6f, nw + 1.2f, noteH + 1.2f, 2.0f,
                         1.0f);
        }

        // 6. Live Contour Pencil gold spline stroke while sketching across Melody!
        if (sketching_ && sketchPts_.size() >= 2) {
            visage::Path trail;
            trail.moveTo(sketchPts_.front().x, sketchPts_.front().y);
            for (std::size_t k = 1; k < sketchPts_.size(); ++k)
                trail.lineTo(sketchPts_[k].x, sketchPts_[k].y);
            p.stroke(trail, colour::withAlpha(colour::gold(), 0.28f), 6.0f);
            p.stroke(trail, colour::gold(), 2.0f);
        }

        // 7. Live Pitch Pill while dragging a note vertically!
        if (draggingNote_ && dragMoved_) {
            const float px = std::clamp(dragStartStep_ * stepW, 4.0f, std::max(4.0f, w - 42.0f));
            const float py = std::clamp(range.y(dragCurrentPitch_) - 18.0f, 2.0f, std::max(2.0f, h - 18.0f));
            const std::string pName = pcName(dragCurrentPitch_) + std::to_string(dragCurrentPitch_ / 12 - 1);
            p.rect(0xe8111822u, px, py, 36.0f, 15.0f, 4.0f);
            p.border(colour::role(role_), px, py, 36.0f, 15.0f, 4.0f, 1.0f);
            p.text(pName, 9.5f, Weight::semibold, colour::white, px, py, 36.0f, 15.0f, visage::Font::kCenter);
        }
    }

    void clearHover() { hover_ = -1; }

    void mouseMove(const visage::MouseEvent& e) override {
        if (role_ == Role::melody && (context_.contourPencil || e.isAltDown())) {
            setCursorStyle(visage::MouseCursor::Crosshair);
            const auto pos = positionInWindow();
            const float inv = 1.0f / context_.scale;
            context_.showTooltip(this, "Contour Pencil: drag across Melody to sketch a chord-snapped melody line",
                                 (pos.x + e.position.x) * inv, pos.y * inv, (pos.y + height()) * inv);
            return;
        }
        const int note = noteAt(e.position);
        if (note != hover_) {
            hover_ = note;
            setCursorStyle(hover_ >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            if (hover_ >= 0) {
                const auto pos = positionInWindow();
                const float inv = 1.0f / context_.scale;
                const auto& n = context_.doc().pattern(context_.focus).notes[static_cast<std::size_t>(hover_)];
                const std::string tip = role_ == Role::chords
                                            ? "Click to inspect chord · Right-click bar to mutate"
                                            : ((n.flags & kNotePinned) != 0
                                                   ? "Pinned " + pcName(n.pitch) + std::to_string(n.pitch / 12 - 1) +
                                                         " · Click to unpin · Drag up/down to repitch · Right-click bar"
                                                   : "Note " + pcName(n.pitch) + std::to_string(n.pitch / 12 - 1) +
                                                         " · Click to pin · Drag up/down to repitch · Right-click bar");
                context_.showTooltip(this, tip, (pos.x + e.position.x) * inv, pos.y * inv, (pos.y + height()) * inv);
            } else {
                context_.clearTooltip(this);
            }
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (!sketching_ && !draggingNote_)
            setCursorStyle(visage::MouseCursor::Arrow);
        context_.clearTooltip(this);
        if (hover_ >= 0) {
            hover_ = -1;
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup()) {
            showBarMenu(e.position.x);
            return;
        }
        context_.clearTooltip(this);
        // Contour Pencil sketch mode on Melody lane (Pencil button OR Alt+drag)
        if (role_ == Role::melody && (context_.contourPencil || e.isAltDown())) {
            sketching_ = true;
            sketchPts_.clear();
            sketchStrokes_.clear();
            recordSketchPoint(e.position);
            setCursorStyle(visage::MouseCursor::Crosshair);
            redraw();
            return;
        }
        const int index = noteAt(e.position);
        if (index < 0)
            return;
        auto& c = context_;
        const Note note = c.doc().pattern(c.focus).notes[static_cast<std::size_t>(index)];
        if (role_ == Role::chords) {
            if (note.span >= 0)
                harmony_.choose(note.span);
            return;
        }
        draggingNote_ = true;
        dragMoved_ = false;
        dragGestureStarted_ = false;
        dragOrigNote_ = note;
        dragStartStep_ = note.start;
        dragCurrentPitch_ = note.pitch;
        dragDownPos_ = e.position;
        redraw();
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (sketching_) {
            recordSketchPoint(e.position);
            redraw();
            return;
        }
        if (!draggingNote_)
            return;
        const float dyPx = (e.position.y - dragDownPos_.y) / context_.scale;
        if (std::abs(dyPx) < 4.5f && !dragMoved_)
            return;
        dragMoved_ = true;
        setCursorStyle(visage::MouseCursor::VerticalResize);
        const float h = height() / context_.scale;
        auto& pat = context_.doc().pattern(context_.focus);
        const RollRange range = rollRange(pat, role_, h);
        const int rawPitch = std::clamp(
            static_cast<int>(std::lround(static_cast<float>(range.hi) -
                                         (e.position.y / context_.scale - range.top) / std::max(1.0f, range.rowH))),
            role_ == Role::bass ? 28 : 48, role_ == Role::bass ? 60 : 90);
        if (rawPitch != dragCurrentPitch_) {
            const ItemRef item = context_.focus;
            const Role role = role_;
            const float oldStart = dragStartStep_;
            const int oldPitch = dragCurrentPitch_;
            const float dur = dragOrigNote_.dur;
            const bool snap = !e.isShiftDown();
            const bool first = !dragGestureStarted_;
            context_.model.editLive([item, role, oldStart, oldPitch, rawPitch, dur, snap, first](Document& d) {
                d.moveOrAddPin(item, role, oldStart, oldPitch, oldStart, rawPitch, dur, snap, first);
            });
            // Sync tracked pitch to whatever scale-snapped pitch landed in pins
            dragCurrentPitch_ = rawPitch;
            for (const auto& pin : context_.song().pins)
                if (pin.item == item && pin.role == role && std::abs(pin.start - oldStart) < 0.15f)
                    dragCurrentPitch_ = pin.pitch;
            dragGestureStarted_ = true;
            context_.changed();
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (sketching_) {
            sketching_ = false;
            const ItemRef item = context_.focus;
            auto strokes = std::move(sketchStrokes_);
            sketchPts_.clear();
            if (strokes.size() >= 2)
                context_.edit(
                    [item, strokes = std::move(strokes)](Document& d) { d.applyMelodyContour(item, strokes); });
            context_.selectPart(Role::melody);
            setCursorStyle(context_.contourPencil ? visage::MouseCursor::Crosshair : visage::MouseCursor::Arrow);
            redraw();
            return;
        }
        if (!draggingNote_)
            return;
        const bool wasDrag = dragMoved_;
        const Note orig = dragOrigNote_;
        draggingNote_ = false;
        dragMoved_ = false;
        setCursorStyle(localBounds().contains(e.position) ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        if (!wasDrag) {
            const ItemRef item = context_.focus;
            context_.edit([item, orig](Document& d) { d.togglePin(item, orig); });
        } else {
            context_.changed();
        }
        context_.selectPart(role_);
        redraw();
    }

  private:
    void recordSketchPoint(visage::Point pos) {
        const float s = context_.scale;
        const float mx = std::clamp(pos.x / s, 0.0f, width() / s);
        const float my = std::clamp(pos.y / s, 2.0f, height() / s - 2.0f);
        sketchPts_.push_back({mx, my});
        auto& pat = context_.doc().pattern(context_.focus);
        const float w = std::max(1.0f, width() / s);
        const float h = height() / s;
        const RollRange range = rollRange(pat, Role::melody, h);
        const float step = mx / w * static_cast<float>(std::max(1, pat.totalSteps()));
        const int pitch = std::clamp(
            static_cast<int>(std::lround(static_cast<float>(range.hi) - (my - range.top) / std::max(1.0f, range.rowH))),
            52, 86);
        sketchStrokes_.push_back({step, pitch});
    }
    void showBarMenu(float xPx) {
        const auto& pat = context_.doc().pattern(context_.focus);
        const int bars = std::max(1, pat.bars);
        const int bar = std::clamp(
            static_cast<int>(std::floor(xPx / std::max(1.0f, width()) * static_cast<float>(bars))), 0, bars - 1);
        const ItemRef item = context_.focus;
        const Role role = role_;
        const std::string title(roleName(role));

        const float s0 = static_cast<float>(bar * kStepsPerBar);
        const float s1 = s0 + static_cast<float>(kStepsPerBar);
        const bool hasBarPins =
            std::any_of(context_.song().pins.begin(), context_.song().pins.end(), [&](const Pin& p) {
                return p.item == item && p.role == role && p.start >= s0 - 0.01f && p.start < s1 - 0.01f;
            });
        const bool hasBarSeeds = std::any_of(context_.song().barSeeds.begin(), context_.song().barSeeds.end(),
                                             [&](const BarSeed& bs) { return bs.item == item && bs.role == role; });

        visage::PopupMenu menu;
        menu.addOption(1, "Mutate Bar " + std::to_string(bar + 1) + " (" + title + ")");
        if (role != Role::chords) {
            menu.addOption(2, "Pin all notes in Bar " + std::to_string(bar + 1));
            if (hasBarPins)
                menu.addOption(3, "Clear pins in Bar " + std::to_string(bar + 1));
        }
        if (hasBarSeeds) {
            menu.addBreak();
            menu.addOption(4, "Reset per-bar mutations for " + title);
        }
        menu.onSelection() = [this, item, role, bar](int id) {
            if (id == 1)
                context_.edit([item, role, bar](Document& d) { d.mutateBar(item, role, bar); });
            else if (id == 2)
                context_.edit([item, role, bar](Document& d) { d.pinBar(item, role, bar); });
            else if (id == 3)
                context_.edit([item, role, bar](Document& d) { d.clearBarPins(item, role, bar); });
            else if (id == 4)
                context_.edit([item, role](Document& d) { d.clearBarSeeds(item, role); });
        };
        menu.show(this);
    }

    int noteAt(visage::Point position) const {
        const float s = context_.scale;
        const float mx = position.x / s;
        const float my = position.y / s;
        const float w = width() / s;
        const float h = height() / s;
        auto& pattern = context_.doc().pattern(context_.focus);
        const float stepW = w / static_cast<float>(std::max(1, pattern.totalSteps()));
        const RollRange range = rollRange(pattern, role_, h);
        const float noteH = std::max(2.0f, range.rowH - 1.0f);
        int best = -1;
        float bestDistance = 1.0e9f;
        for (std::size_t i = 0; i < pattern.notes.size(); ++i) {
            const auto& n = pattern.notes[i];
            if (n.role != role_)
                continue;
            const float x = n.start * stepW;
            const float nw = std::max(2.0f, n.dur * stepW - 1.0f);
            const float y = range.y(n.pitch);
            constexpr float slop = 2.5f;
            if (mx < x - slop || mx > x + nw + slop || my < y - slop || my > y + noteH + slop)
                continue;
            const float dy = std::abs(my - (y + noteH * 0.5f));
            const float dx = mx < x ? x - mx : (mx > x + nw ? mx - x - nw : 0.0f);
            const float distance = dx + dy;
            if (distance < bestDistance) {
                bestDistance = distance;
                best = static_cast<int>(i);
            }
        }
        return best;
    }

    Context& context_;
    Role role_;
    HarmonyView& harmony_;
    int hover_ = -1;
    bool sketching_ = false;
    std::vector<visage::Point> sketchPts_;
    std::vector<std::pair<float, int>> sketchStrokes_;
    bool draggingNote_ = false;
    bool dragMoved_ = false;
    bool dragGestureStarted_ = false;
    Note dragOrigNote_{};
    float dragStartStep_ = 0.0f;
    int dragCurrentPitch_ = 60;
    visage::Point dragDownPos_{};
};

// ---------------------------------------------------------------------------------------------------------------
// Groove & Expression lane: one cell per 16th. Left-click cycles Off -> Accent -> Rest -> Fill -> Roll 1/32 -> Off.
// Right-click opens direct step-type picker. Route-owned cells draw dimmer.

class Timeline::StutterView final : public visage::Frame {
  public:
    explicit StutterView(Context& context) : context_(context) {}

    void draw(visage::Canvas& canvas) override {
        const Paint p{canvas, context_.scale};
        const float w = width() / p.s;
        const float h = height() / p.s;
        p.rect(colour::cell, 0.0f, 0.0f, w, h, 8.0f);
        auto& pattern = context_.doc().pattern(context_.focus);
        const auto& user = itemStutter(context_.song(), context_.focus);
        const int total = std::max(1, pattern.totalSteps());
        const float stepW = w / static_cast<float>(total);
        const bool anyTarget = (context_.song().grooveMask & 0x0Fu) != 0u;
        const float scopeAlpha = anyTarget ? 1.0f : 0.32f;

        for (int st = 4; st < total; st += 4)
            p.rect(st % kStepsPerBar == 0 ? colour::gridBar : colour::gridBeat, static_cast<float>(st) * stepW - 0.5f,
                   2.0f, 1.0f, h - 4.0f);

        for (int st = 0; st < total; ++st) {
            const float x = static_cast<float>(st) * stepW;
            if (st == hover_)
                p.rect(colour::withAlpha(colour::white, 0.06f), x, 2.0f, stepW, h - 4.0f, 2.0f);
            Stutter cell = Stutter::none;
            bool own = false;
            if (auto it = user.find(st); it != user.end() && it->second != Stutter::none) {
                cell = it->second;
                own = true;
            } else if (auto jt = pattern.cells.find(st); jt != pattern.cells.end()) {
                cell = jt->second;
            }
            const float cx = x + stepW * 0.5f;
            const float inset = std::min(2.0f, stepW * 0.18f);
            const float cw = std::max(2.0f, stepW - 2.0f * inset);
            const float a = (own ? 1.0f : 0.55f) * (own ? scopeAlpha : 1.0f);

            switch (cell) {
            case Stutter::none:
                p.circle(st % kStepsPerBar == 0 ? kDotBar : kDotBeat, cx, h * 0.5f, st % 4 == 0 ? 1.8f : 1.0f);
                break;
            case Stutter::accent: {
                // Warm gold accent pillar + crisp bright cap
                const unsigned col = colour::withAlpha(colour::gold(), a);
                p.rect(colour::withAlpha(colour::gold(), 0.24f * a), x + inset, 6.0f, cw, h - 12.0f, 2.0f);
                p.rect(col, x + inset, 6.0f, cw, 3.0f, 1.0f);
                p.line(col, cx - std::min(2.6f, cw * 0.35f), h * 0.5f + 3.0f, cx, h * 0.5f - 1.5f, 1.3f);
                p.line(col, cx, h * 0.5f - 1.5f, cx + std::min(2.6f, cw * 0.35f), h * 0.5f + 3.0f, 1.3f);
                break;
            }
            case Stutter::gate: {
                // Crisp Rest / Drop cut frame with diagonal mute cross
                const unsigned col = colour::withAlpha(colour::hot, 0.85f * a);
                p.border(col, x + inset, 8.0f, cw, h - 16.0f, 2.0f, 1.2f);
                if (cw >= 5.0f) {
                    p.line(col, x + inset + 2.0f, 10.5f, x + inset + cw - 2.0f, h - 10.5f, 1.1f);
                    p.line(col, x + inset + cw - 2.0f, 10.5f, x + inset + 2.0f, h - 10.5f, 1.1f);
                }
                break;
            }
            case Stutter::fill: {
                // Bright cyan rising pickup staircase
                const unsigned col = colour::withAlpha(colour::role(Role::chords), a);
                const float halfW = std::max(1.0f, (cw - 1.5f) * 0.5f);
                p.rect(colour::withAlpha(colour::role(Role::chords), 0.7f * a), x + inset, h * 0.5f, halfW,
                       h * 0.5f - 7.0f, 1.2f);
                p.rect(col, x + inset + halfW + 1.5f, 7.0f, halfW, h - 14.0f, 1.2f);
                break;
            }
            case Stutter::r32:
            case Stutter::r64: {
                const unsigned ink = colour::stutter();
                const int k = cell == Stutter::r32 ? 2 : 4;
                const float sub = std::max(0.0f, stepW - 2.0f * inset) / static_cast<float>(k);
                for (int j = 0; j < k; ++j)
                    p.rect(colour::withAlpha(ink, a), x + inset + static_cast<float>(j) * sub, 7.0f,
                           std::max(0.6f, sub - std::min(1.2f, sub * 0.4f)), h - 14.0f, 1.0f);
                break;
            }
            }
        }
    }

    void mouseEnter(const visage::MouseEvent& e) override {
        setCursorStyle(visage::MouseCursor::Pointing);
        hover_ = stepAt(e.position.x);
        updateTooltip(e.position.x);
        redraw();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int st = stepAt(e.position.x);
        if (st != hover_) {
            hover_ = st;
            updateTooltip(e.position.x);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        setCursorStyle(visage::MouseCursor::Arrow);
        context_.clearTooltip(this);
        hover_ = -1;
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int st = stepAt(e.position.x);
        if (st < 0)
            return;
        if (e.shouldTriggerPopup()) {
            showStepMenu(st);
            return;
        }
        const ItemRef item = context_.focus;
        context_.edit([item, st](Document& d) { d.cycleStutter(item, st); });
        updateTooltip(e.position.x);
    }

  private:
    void updateTooltip(float xPx) {
        const int st = stepAt(xPx);
        const auto pos = positionInWindow();
        const float inv = 1.0f / context_.scale;
        if (st < 0)
            return;
        const auto& cells = context_.doc().pattern(context_.focus).cells;
        const auto it = cells.find(st);
        const Stutter cur = it == cells.end() ? Stutter::none : it->second;
        const int bar = st / 16 + 1;
        const int beat = (st % 16) / 4 + 1;
        const int sub = st % 4 + 1;
        const std::string tip = "Groove " + std::to_string(bar) + "." + std::to_string(beat) + "." +
                                std::to_string(sub) + " (" + std::string(grooveLabel(cur)) +
                                ") · Click: Accent → Rest → Fill → Roll · Right-click to pick";
        context_.showTooltip(this, tip, (pos.x + xPx) * inv, pos.y * inv, (pos.y + height()) * inv);
    }

    void showStepMenu(int st) {
        const ItemRef item = context_.focus;
        const auto& user = itemStutter(context_.song(), item);
        const auto it = user.find(st);
        const Stutter cur = it == user.end() ? Stutter::none : it->second;
        visage::PopupMenu menu;
        menu.addOption(1, "Accent (velocity push)").select(cur == Stutter::accent);
        menu.addOption(2, "Rest / Drop (clean cut)").select(cur == Stutter::gate);
        menu.addOption(3, "Fill / Pickup (grace note)").select(cur == Stutter::fill);
        menu.addOption(4, "Roll 1/32 (stutter)").select(cur == Stutter::r32);
        menu.addOption(5, "Roll 1/64 (rapid stutter)").select(cur == Stutter::r64);
        menu.addBreak();
        menu.addOption(6, "Clear step").enable(cur != Stutter::none);
        menu.addOption(7, "Clear all groove steps").enable(!user.empty());
        menu.onSelection() = [this, item, st](int id) {
            if (id == 1)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::accent); });
            else if (id == 2)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::gate); });
            else if (id == 3)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::fill); });
            else if (id == 4)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::r32); });
            else if (id == 5)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::r64); });
            else if (id == 6)
                context_.edit([item, st](Document& d) { d.setGrooveCell(item, st, Stutter::none); });
            else if (id == 7)
                context_.edit([item](Document& d) { d.clearGroove(item); });
        };
        menu.show(this);
    }

    int stepAt(float x) const {
        auto& pattern = context_.doc().pattern(context_.focus);
        const int total = std::max(1, pattern.totalSteps());
        const int st = static_cast<int>(std::floor(x / std::max(1.0f, width()) * static_cast<float>(total)));
        return st >= 0 && st < total ? st : -1;
    }

    Context& context_;
    int hover_ = -1;
};

// ---------------------------------------------------------------------------------------------------------------
// The playhead, above everything, when the focused item is the one playing.

class Timeline::Playhead final : public visage::Frame {
  public:
    explicit Playhead(Context& context) : context_(context) { setIgnoresMouseEvents(true, false); }

    // -1 hides it
    int position() const {
        const auto& t = context_.model.telemetry();
        if (!t.playing || t.performance.item != context_.focus)
            return -1;
        const float total = static_cast<float>(std::max(1, t.playingBars) * kStepsPerBar);
        return static_cast<int>(std::lround(std::clamp(t.stepInItem / total, 0.0f, 1.0f) * 4000.0f));
    }

    void draw(visage::Canvas& canvas) override {
        const int pos = position();
        if (pos < 0)
            return;
        const Paint p{canvas, context_.scale};
        const float h = height() / p.s;
        const float x = 6.0f + static_cast<float>(pos) / 4000.0f * kGridW;
        // GPU Playhead Wake: luminous trailing gradient sweep behind the playhead!
        const float wakeW = std::min(26.0f, std::max(0.0f, x - 6.0f));
        if (wakeW > 1.0f)
            p.hgrad(0x0038bce0u, colour::withAlpha(colour::role(Role::chords), 0.16f), x - wakeW, 0.0f, wakeW, h);
        p.rect(colour::withAlpha(colour::white, 0.06f), x - 5.0f, 0.0f, 11.5f, h, 5.0f);
        p.rect(colour::withAlpha(colour::white, 0.11f), x - 2.0f, 0.0f, 5.5f, h, 2.5f);
        p.rect(0xfff2f5f8u, x, 0.0f, 1.5f, h);
        p.canvas.setColor(0xfff2f5f8u);
        p.canvas.triangle(p.px(x - 3.5f), p.px(0.0f), p.px(x + 5.0f), p.px(0.0f), p.px(x + 0.75f), p.px(5.0f));
    }

  private:
    Context& context_;
};

// ---------------------------------------------------------------------------------------------------------------

Timeline::Timeline(Context& context) : Panel(context) {
    harmony_ = std::make_unique<HarmonyView>(context);
    addChild(harmony_.get());
    for (std::size_t i = 0; i < kLaneRoles.size(); ++i) {
        lanes_[i] = std::make_unique<LaneView>(context, kLaneRoles[i], *harmony_);
        addChild(lanes_[i].get());
    }
    stutter_ = std::make_unique<StutterView>(context);
    addChild(stutter_.get());

    // Harmony Lock + Harmony Mutate + Heroic Global Mutate ("New Idea")
    harmonyLock_ = std::make_unique<Control>(context);
    harmonyMutate_ = std::make_unique<Control>(context);
    globalMutate_ = std::make_unique<Control>(context);
    for (auto* b : {harmonyLock_.get(), harmonyMutate_.get(), globalMutate_.get()})
        addChild(b);

    harmonyLock_->setup(Control::Look::custom, "Lock Harmony",
                        [this] { context_.edit([](Document& d) { d.toggleHarmonyLock(); }); });
    harmonyLock_->setAccessibleName("Lock Harmony");
    harmonyLock_->setAnnounce(Control::Announce::toggle);
    harmonyLock_->setTooltip("Lock Harmony — keeps current chords untouched during New Idea");
    harmonyLock_->setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const bool on = c.on();
        const unsigned fill = on            ? colour::mix(kSmallButton, colour::gold(), 0.28f)
                              : c.pressed() ? colour::buttonPressed
                              : c.hovered() ? kSmallButtonHover
                                            : kSmallButton;
        p.rect(fill, 0.0f, 0.0f, w, h, 4.0f);
        if (on)
            p.border(colour::withAlpha(colour::gold(), 0.75f), 0.0f, 0.0f, w, h, 4.0f);
        p.lockIcon(on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim), w * 0.5f, h * 0.5f + 0.5f,
                   10.5f, on);
    });

    harmonyMutate_->setup(Control::Look::custom, "Mutate Harmony", [this] {
        if (context_.focus.isBridge()) {
            const int bIdx = context_.focus.index;
            context_.edit([bIdx](Document& d) { d.mutateBridgeChords(bIdx); });
            return;
        }
        const int sec = context_.focus.index;
        const Mutation m = context_.mutation;
        context_.edit([sec, m](Document& d) { d.mutateHarmony(sec, m); });
    });
    harmonyMutate_->setAccessibleName("Mutate Harmony in key");
    harmonyMutate_->setTooltip("Generate fresh chords in key (or mutate bridge chords when viewing a bridge)");
    harmonyMutate_->setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned fill = c.pressed() ? colour::buttonPressed : c.hovered() ? kSmallButtonHover : kSmallButton;
        p.rect(fill, 0.0f, 0.0f, w, h, 4.0f);
        const unsigned ink = !c.enabled()  ? colour::withAlpha(colour::textDim, 0.35f)
                             : c.hovered() ? colour::text
                                           : colour::textDim;
        p.diceIcon(ink, w * 0.5f, h * 0.5f, 10.5f);
    });

    globalMutate_->setup(Control::Look::custom, "New Idea", [this] {
        const ItemRef focus = context_.focus;
        const Mutation m = context_.mutation;
        context_.edit([focus, m](Document& d) { d.globalMutate(focus, m, false); });
    });
    globalMutate_->onRightClick = [this] { showGlobalMutateMenu(); };
    globalMutate_->setAccessibleName("Global Mutate — New Idea in key");
    globalMutate_->setTooltip(
        "Global Mutate — roll a fresh in-key idea around locked parts & chords · Right-click for options");
    globalMutate_->setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned accent = colour::role(Role::chords);
        const unsigned fill = c.pressed()   ? colour::mix(colour::raised, accent, 0.30f)
                              : c.hovered() ? colour::mix(colour::raised, accent, 0.22f)
                                            : colour::mix(colour::raised, accent, 0.13f);
        p.rect(fill, 0.5f, 0.5f, w - 1.0f, h - 1.0f, 7.0f);
        p.border(colour::withAlpha(accent, c.hovered() ? 0.85f : 0.52f), 0.0f, 0.0f, w, h, 7.0f);
        p.diceIcon(colour::white, 17.0f, h * 0.5f, 12.0f);
        p.text("New Idea", 11.5f, Weight::semibold, colour::white, 26.0f, 0.0f, w - 30.0f, h, visage::Font::kCenter);
    });

    // Groove header controls: target scope + Swing & Humanize draggable pills.
    grooveScope_ = std::make_unique<Control>(context);
    addChild(grooveScope_.get());
    grooveScope_->setup(Control::Look::custom, "ALL", [this] { showGrooveScopeMenu(); });
    grooveScope_->setAccessibleName("Groove target parts and presets");
    grooveScope_->setTooltip("Choose which parts Groove affects, load groove presets, or clear steps");
    grooveScope_->setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const unsigned fill = c.pressed() ? colour::buttonPressed : c.hovered() ? kSmallButtonHover : kSmallButton;
        p.rect(fill, 0.0f, 0.0f, w, h, 4.0f);
        p.border(c.hovered() ? colour::hoverEdge : colour::edge, 0.0f, 0.0f, w, h, 4.0f);
        p.text(c.label(), 9.0f, Weight::semibold, c.hovered() ? colour::text : colour::textDim, 0.0f, 0.0f, w, h,
               visage::Font::kCenter);
    });

    swingPill_ = std::make_unique<FeelPill>(
        context, "Sw", 0.65f, colour::gold(), [this] { return context_.song().swing; },
        [this](float v, bool start) { context_.model.editLive([v, start](Document& d) { d.setSwing(v, start); }); },
        "16th-note Swing — drag horizontally, click to step, or double-click to reset");
    humanizePill_ = std::make_unique<FeelPill>(
        context, "Hum", 1.0f, colour::role(Role::chords), [this] { return context_.song().humanize; },
        [this](float v, bool start) { context_.model.editLive([v, start](Document& d) { d.setHumanize(v, start); }); },
        "Humanize micro-timing & velocity — drag horizontally, click to step, or double-click to reset");
    addChild(swingPill_.get());
    addChild(humanizePill_.get());

    // Contour Pencil toggle on Melody lane header
    melodyDraw_ = std::make_unique<Control>(context);
    addChild(melodyDraw_.get());
    melodyDraw_->setOnTop(true);
    melodyDraw_->setup(Control::Look::custom, "Draw", [this] {
        context_.contourPencil = !context_.contourPencil;
        melodyDraw_->setOn(context_.contourPencil);
        context_.changed();
    });
    melodyDraw_->setAccessibleName("Melody Contour Pencil");
    melodyDraw_->setAnnounce(Control::Announce::toggle);
    melodyDraw_->setTooltip("Contour Pencil — drag across Melody lane to draw a chord-snapped melody (or hold Alt)");
    melodyDraw_->setPainter([](const Paint& p, const Control& c) {
        const float w = c.width() / p.s;
        const float h = c.height() / p.s;
        const bool on = c.on();
        p.rect(on ? colour::mix(kSmallButton, colour::gold(), 0.30f) : (c.hovered() ? kSmallButtonHover : kSmallButton),
               0.0f, 0.0f, w, h, 4.0f);
        p.border(on ? colour::withAlpha(colour::gold(), 0.80f)
                    : colour::withAlpha(c.hovered() ? colour::hoverEdge : colour::edge, 0.75f),
                 0.0f, 0.0f, w, h, 4.0f);
        p.text("DRAW", 7.8f, Weight::semibold, on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim),
               0.0f, 0.0f, w, h, visage::Font::kCenter);
    });

    // Part headers
    for (std::size_t i = 0; i < kLaneRoles.size(); ++i) {
        const Role role = kLaneRoles[i];
        auto& h = headers_[i];
        h.select = std::make_unique<Control>(context);
        h.channel = std::make_unique<Control>(context);
        h.prevStyle = std::make_unique<Control>(context);
        h.nextStyle = std::make_unique<Control>(context);
        h.mutate = std::make_unique<Control>(context);
        h.lock = std::make_unique<Control>(context);
        h.mute = std::make_unique<Control>(context);
        h.solo = std::make_unique<Control>(context);
        addChild(h.select.get());
        for (auto* b : {h.channel.get(), h.prevStyle.get(), h.nextStyle.get(), h.mutate.get(), h.lock.get(),
                        h.mute.get(), h.solo.get()}) {
            addChild(b);
            b->setOnTop(true);
        }
        const std::string title(roleName(role));
        h.select->setup(Control::Look::custom, title, [this, role] { context_.selectPart(role); });
        h.select->setAccessibleName(title + " part");
        h.select->setTooltip("Drag onto a DAW track/clip for " + title + " MIDI · Click to edit shapes & density");
        h.select->onDragOut = [this, role] { context_.model.dragMidi(DragScope::item, context_.focus, role); };
        h.select->setPainter([this, role, title](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float hh = c.height() / p.s;
            const bool selected = context_.sel.kind == SelKind::part && context_.sel.role == role;
            const bool audible = roleAudible(context_.song(), role);
            if (selected)
                p.rect(kHeaderSelected, 0.0f, 0.0f, w, hh, 8.0f);
            else if (c.hovered())
                p.rect(kHeaderHover, 0.0f, 0.0f, w, hh, 8.0f);
            p.rect(colour::withAlpha(colour::role(role), audible ? 1.0f : 0.3f), 0.0f, 6.0f, 2.0f, hh - 12.0f, 1.0f);
            const float top = (hh - 50.0f) * 0.5f;
            p.dragGripIcon(c.hovered() ? colour::role(role) : colour::withAlpha(colour::textFaint, 0.72f), 7.5f,
                           top + 7.5f, 8.0f);
            p.textAt(title, 11.2f, Weight::semibold, audible ? colour::text : colour::textDim, 14.0f, top + 11.0f);
            p.text(ellipsize(styleText(context_.song(), role), 10.0f, Weight::medium, w - 42.0f), 10.0f, Weight::medium,
                   audible ? colour::textDim : colour::textFaint, 21.0f, top + 15.0f, w - 40.0f, 15.0f,
                   visage::Font::kCenter);
        });

        h.channel->setup(Control::Look::custom, "CH",
                         [this, role, i] { showChannelMenu(role, headers_[i].channel.get()); });
        h.channel->setAccessibleName(title + " MIDI channel");
        h.channel->setTooltip("Click to choose MIDI output channel (CH 1–16) for " + title);
        h.channel->setPainter([this, role](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float hh = c.height() / p.s;
            const int ch = context_.song().channelFor(role);
            const bool custom = context_.song().part(role).midiChannel > 0;
            if (c.hovered() || custom)
                p.rect(c.hovered() ? kSmallButtonHover : colour::mix(kSmallButton, colour::role(role), 0.18f), 0.0f,
                       0.0f, w, hh, 4.0f);
            p.text("CH " + std::to_string(ch), 8.5f, Weight::semibold,
                   custom ? colour::role(role) : (c.hovered() ? colour::text : colour::textFaint), 0.0f, 0.0f, w, hh,
                   visage::Font::kCenter);
        });

        const auto stepPainter = [](const Paint& p, const Control& c) {
            const float w = c.width() / p.s;
            const float hh = c.height() / p.s;
            if (c.hovered() || c.pressed())
                p.rect(c.pressed() ? colour::buttonPressed : kSmallButtonHover, 0.0f, 0.0f, w, hh, 3.0f);
            p.text(c.label(), 11.5f, Weight::semibold, c.hovered() ? colour::text : colour::textFaint, 0.0f, -0.5f, w,
                   hh, visage::Font::kCenter);
        };
        h.prevStyle->setup(Control::Look::custom, "‹",
                           [this, role] { context_.edit([role](Document& d) { d.stepStyle(role, -1); }); });
        h.prevStyle->setPainter(stepPainter);
        h.prevStyle->setAccessibleName("Previous " + title + " shape");
        h.prevStyle->setTooltip("Previous " + title + " shape");

        h.nextStyle->setup(Control::Look::custom, "›",
                           [this, role] { context_.edit([role](Document& d) { d.stepStyle(role, 1); }); });
        h.nextStyle->setPainter(stepPainter);
        h.nextStyle->setAccessibleName("Next " + title + " shape");
        h.nextStyle->setTooltip("Next " + title + " shape");

        const auto smallPainter = [role](int kind) {
            // kind: 0 = label (M/S), 1 = dice, 2 = lock
            return [role, kind](const Paint& p, const Control& c) {
                const float w = c.width() / p.s;
                const float hh = c.height() / p.s;
                const bool on = c.on();
                const unsigned onFill =
                    kind == 2 ? colour::mix(kSmallButton, colour::gold(), 0.28f) : colour::role(role);
                const unsigned fill = on            ? onFill
                                      : c.pressed() ? colour::buttonPressed
                                      : c.hovered() ? kSmallButtonHover
                                                    : kSmallButton;
                p.rect(fill, 0.0f, 0.0f, w, hh, 4.0f);
                if (kind == 2 && on)
                    p.border(colour::withAlpha(colour::gold(), 0.75f), 0.0f, 0.0f, w, hh, 4.0f);
                const unsigned ink = kind == 2 ? (on ? colour::gold() : (c.hovered() ? colour::text : colour::textDim))
                                               : (on ? colour::ink : (c.hovered() ? colour::text : colour::textDim));
                if (kind == 1)
                    p.diceIcon(ink, w * 0.5f, hh * 0.5f, 10.5f);
                else if (kind == 2)
                    p.lockIcon(ink, w * 0.5f, hh * 0.5f + 0.5f, 10.5f, on);
                else
                    p.text(c.label(), 9.5f, Weight::semibold, ink, 0.0f, 0.0f, w, hh, visage::Font::kCenter);
            };
        };
        h.mutate->setup(Control::Look::custom, "Mutate", [this, role] {
            const Mutation m = context_.mutation;
            const ItemRef focus = context_.focus;
            context_.edit([role, m, focus](Document& d) { d.mutate(role, m, focus); });
        });
        h.mutate->setPainter(smallPainter(1));
        h.mutate->setAccessibleName("Mutate " + title);
        h.mutate->setTooltip("Generate a fresh musical take for " + title);

        h.lock->setup(Control::Look::custom, "Lock",
                      [this, role] { context_.edit([role](Document& d) { d.togglePartLock(role); }); });
        h.lock->setPainter(smallPainter(2));
        h.lock->setAccessibleName("Lock " + title);
        h.lock->setAnnounce(Control::Announce::toggle);
        h.lock->setTooltip("Lock " + title + " — keeps it anchored while New Idea builds other parts around it");

        h.mute->setup(Control::Look::custom, "M",
                      [this, role] { context_.edit([role](Document& d) { d.toggleMute(role); }); });
        h.mute->setPainter(smallPainter(0));
        h.mute->setAccessibleName("Mute " + title);
        h.mute->setAnnounce(Control::Announce::toggle);
        h.mute->setTooltip("Mute " + title);

        h.solo->setup(Control::Look::custom, "S",
                      [this, role] { context_.edit([role](Document& d) { d.toggleSolo(role); }); });
        h.solo->setPainter(smallPainter(0));
        h.solo->setAccessibleName("Solo " + title);
        h.solo->setAnnounce(Control::Announce::toggle);
        h.solo->setTooltip("Solo " + title);
    }

    playhead_ = std::make_unique<Playhead>(context);
    addChild(playhead_.get());
    playhead_->setOnTop(true);
}

Timeline::~Timeline() = default;

void Timeline::showGlobalMutateMenu() {
    const ItemRef focus = context_.focus;
    visage::PopupMenu menu;
    menu.addOption(1, "New Idea · Nudge (subtle variations)");
    menu.addOption(2, "New Idea · Twist (fresh grooves & chords)");
    menu.addOption(3, "New Idea · Rewrite (bold in-key idea)");
    menu.addOption(4, "New Idea + Roll Shapes (new styles & grooves)");
    menu.addBreak();
    menu.addOption(5, "Unlock all parts & chords");
    menu.onSelection() = [this, focus](int id) {
        if (id == 1)
            context_.edit([focus](Document& d) { d.globalMutate(focus, Mutation::nudge, false); });
        else if (id == 2)
            context_.edit([focus](Document& d) { d.globalMutate(focus, Mutation::twist, false); });
        else if (id == 3)
            context_.edit([focus](Document& d) { d.globalMutate(focus, Mutation::rewrite, false); });
        else if (id == 4)
            context_.edit([focus](Document& d) { d.globalMutate(focus, Mutation::rewrite, true); });
        else if (id == 5)
            context_.edit([](Document& d) { d.unlockAll(); });
    };
    menu.show(globalMutate_.get());
}

void Timeline::showChannelMenu(Role role, visage::Frame* anchor) {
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
    menu.show(anchor);
}

void Timeline::showGrooveScopeMenu() {
    const auto& s = context_.song();
    const ItemRef focus = context_.focus;
    visage::PopupMenu menu;
    menu.addOption(1, "Affect Melody").select(s.grooveAffects(Role::melody));
    menu.addOption(2, "Affect Chords").select(s.grooveAffects(Role::chords));
    menu.addOption(3, "Affect Arp").select(s.grooveAffects(Role::arp));
    menu.addOption(4, "Affect Bass").select(s.grooveAffects(Role::bass));
    menu.addOption(5, "Affect All Parts").select((s.grooveMask & 0x0Fu) == 0x0Fu);
    menu.addBreak();
    menu.addOption(10, "Preset: UKG Pocket");
    menu.addOption(11, "Preset: Funk Breaks");
    menu.addOption(12, "Preset: Syncopated Drop");
    menu.addOption(13, "Preset: Turnaround Fill");
    menu.addBreak();
    menu.addOption(30, "Kick Pocket: Off").select(s.kickMode == KickMode::off);
    menu.addOption(31, "Kick Pocket: Duck Bass around Kick").select(s.kickMode == KickMode::duck);
    menu.addOption(32, "Kick Pocket: Lock Bass to Kick").select(s.kickMode == KickMode::lock);
    const bool scOn = context_.model.sidechainActive();
    menu.addOption(33, scOn ? "Sync Kick from Live Sidechain (active)" : "Sync Kick from Live Sidechain").enable(scOn);
    menu.addOption(34, "Kick Pattern: 4-on-Floor").select(s.kickMask == 0x1111u);
    menu.addOption(35, "Kick Pattern: Breakbeat / 2-Step").select(s.kickMask == 0x0411u);
    menu.addOption(36, "Kick Pattern: Halftime").select(s.kickMask == 0x0401u);
    menu.addBreak();
    menu.addOption(20, "Clear groove steps");
    menu.onSelection() = [this, focus](int id) {
        if (id == 1)
            context_.edit([](Document& d) { d.toggleGrooveRole(Role::melody); });
        else if (id == 2)
            context_.edit([](Document& d) { d.toggleGrooveRole(Role::chords); });
        else if (id == 3)
            context_.edit([](Document& d) { d.toggleGrooveRole(Role::arp); });
        else if (id == 4)
            context_.edit([](Document& d) { d.toggleGrooveRole(Role::bass); });
        else if (id == 5)
            context_.edit([](Document& d) { d.setGrooveMask(0x0Fu); });
        else if (id >= 10 && id <= 13)
            context_.edit([focus, preset = id - 10](Document& d) { d.applyGroovePreset(focus, preset); });
        else if (id == 20)
            context_.edit([focus](Document& d) { d.clearGroove(focus); });
        else if (id == 30)
            context_.edit([](Document& d) { d.setKickMode(KickMode::off); });
        else if (id == 31)
            context_.edit([](Document& d) { d.setKickMode(KickMode::duck); });
        else if (id == 32)
            context_.edit([](Document& d) { d.setKickMode(KickMode::lock); });
        else if (id == 33) {
            const auto mask = context_.model.detectedKickMask();
            context_.edit([mask](Document& d) {
                d.setKickMask(mask);
                if (d.song().kickMode == KickMode::off)
                    d.setKickMode(KickMode::duck);
            });
        } else if (id == 34)
            context_.edit([](Document& d) { d.setKickMask(0x1111u); });
        else if (id == 35)
            context_.edit([](Document& d) { d.setKickMask(0x0411u); });
        else if (id == 36)
            context_.edit([](Document& d) { d.setKickMask(0x0401u); });
    };
    menu.show(grooveScope_.get());
}

void Timeline::sync() {
    harmony_->sync();
    const auto& song = context_.song();
    harmonyLock_->setOn(song.harmonyLocked);
    harmonyMutate_->setEnabled(!song.harmonyLocked);
    melodyDraw_->setOn(context_.contourPencil);
    grooveScope_->setLabel(song.kickMode != KickMode::off ? (song.kickMode == KickMode::duck ? "K·DUCK" : "K·LOCK")
                                                          : grooveScopeLabel(song.grooveMask));
    swingPill_->redraw();
    humanizePill_->redraw();
    for (std::size_t i = 0; i < kLaneRoles.size(); ++i) {
        const Role role = kLaneRoles[i];
        auto& h = headers_[i];
        h.lock->setOn(song.part(role).locked);
        h.mute->setOn(song.part(role).mute);
        h.solo->setOn(song.part(role).solo);
        h.mutate->setAccessibleName("Mutate " + h.select->label() + " (" +
                                    std::string(mutationName(context_.mutation)) + ")");
        h.channel->redraw();
        h.select->redraw();
        lanes_[i]->clearHover();
        lanes_[i]->redraw();
    }
    stutter_->redraw();
    playhead_->redraw();
}

void Timeline::layoutChildren() {
    const auto& c = context_;
    const float hy = rowY(1);
    place(*harmony_, c, kGridX, hy, kGridW, kHarmonyH);
    place(*harmonyLock_, c, kHeadX + 80.0f, hy + 6.0f, 20.0f, 18.0f);
    place(*harmonyMutate_, c, kHeadX + 103.0f, hy + 6.0f, 20.0f, 18.0f);
    place(*globalMutate_, c, kHeadX + 4.0f, hy + 58.0f, kHeadW - 8.0f, 28.0f);

    for (std::size_t i = 0; i < kLaneRoles.size(); ++i) {
        const float y = rowY(static_cast<int>(i) + 2);
        const float h = kLaneH[i];
        place(*lanes_[i], c, kGridX, y, kGridW, h);
        auto& head = headers_[i];
        place(*head.select, c, kHeadX, y, kHeadW, h);
        const float top = y + (h - 50.0f) * 0.5f;
        place(*head.channel, c, kHeadX + kHeadW - 38.0f, top + 0.0f, 34.0f, 14.0f);
        if (kLaneRoles[i] == Role::melody)
            place(*melodyDraw_, c, kHeadX + 58.0f, top + 0.0f, 30.0f, 14.0f);
        place(*head.prevStyle, c, kHeadX + 7.0f, top + 15.0f, 14.0f, 15.0f);
        place(*head.nextStyle, c, kHeadX + kHeadW - 18.0f, top + 15.0f, 14.0f, 15.0f);
        const float btnY = top + 32.0f;
        place(*head.mutate, c, kHeadX + 9.0f, btnY, 24.0f, 18.0f);
        place(*head.lock, c, kHeadX + 38.0f, btnY, 24.0f, 18.0f);
        place(*head.mute, c, kHeadX + 67.0f, btnY, 24.0f, 18.0f);
        place(*head.solo, c, kHeadX + 96.0f, btnY, 24.0f, 18.0f);
    }

    const float sy = rowY(6);
    place(*stutter_, c, kGridX, sy, kGridW, kStutterH);
    place(*grooveScope_, c, kHeadX + 60.0f, sy + 2.0f, 64.0f, 16.0f);
    place(*swingPill_, c, kHeadX + 8.0f, sy + 20.0f, 56.0f, 16.0f);
    place(*humanizePill_, c, kHeadX + 68.0f, sy + 20.0f, 56.0f, 16.0f);

    place(*playhead_, c, kGridX - 6.0f, kTop, kGridW + 12.0f, designHeight() - 2.0f * kTop);
}

void Timeline::live() {
    const int pos = playhead_->position();
    if (pos != playheadShown_) {
        playheadShown_ = pos;
        playhead_->redraw();
        // Refresh lane SDF note-impact blooms smoothly during live playback.
        const int tick = pos >= 0 ? (pos / 12) : -1;
        if (tick != bloomTick_) {
            bloomTick_ = tick;
            for (auto& lane : lanes_)
                lane->redraw();
        }
    }
}

void Timeline::draw(visage::Canvas& canvas) {
    const Paint p{canvas, context_.scale};
    chrome(p);
    const auto& song = context_.song();
    auto& pattern = context_.doc().pattern(context_.focus);
    const ItemRef focus = context_.focus;

    // Ruler header and ruler
    std::string label;
    if (focus.isBridge())
        label = itemLetters(song, focus) + " · " + itemName(song, focus);
    else
        label = sectionLetter(focus.index) + " · " + itemName(song, focus) + " · " + keyName(pattern.key);
    p.text(ellipsize(label, 10.5f, Weight::semibold, kHeadW - 4.0f), 10.5f, Weight::semibold, colour::textDim,
           kHeadX + 2.0f, kTop, kHeadW - 2.0f, kRulerH);
    const int total = std::max(1, pattern.totalSteps());
    const float stepW = kGridW / static_cast<float>(total);
    for (int bar = 0; bar < total / kStepsPerBar; ++bar) {
        const float x = kGridX + static_cast<float>(bar * kStepsPerBar) * stepW;
        p.textAt(std::to_string(bar + 1), 10.5f, Weight::semibold, colour::textDim, x + 4.0f, kTop + 13.0f);
        if (4.0f * stepW < 18.0f)
            continue; // long sections: bar numbers only, the beat labels would collide
        for (int q = 1; q < 4; ++q)
            p.textAt("." + std::to_string(q + 1), 9.0f, Weight::medium, colour::quiet,
                     x + static_cast<float>(q * 4) * stepW + 3.0f, kTop + 13.0f);
    }

    // Harmony header
    const float hy = rowY(1);
    p.textAt("Harmony", 12.0f, Weight::semibold, colour::text, kHeadX + 4.0f, hy + 19.0f);
    std::string sub;
    if (focus.isBridge())
        sub = "Bridge · " + keyShort(pattern.key) + " " + std::string(kArrow) + " " + keyShort(pattern.toKey);
    else
        sub = "Voice motion " + std::to_string(voiceMotion(pattern)) + " st";
    p.textAt(ellipsize(sub, 10.0f, Weight::medium, kHeadW - 8.0f), 10.0f, Weight::medium, colour::textDim,
             kHeadX + 4.0f, hy + 41.0f);

    // Groove header
    const float sy = rowY(6);
    p.rect(colour::stutter(), kHeadX, sy + 4.0f, 2.0f, kStutterH - 8.0f, 1.0f);
    p.textAt("Groove", 11.5f, Weight::semibold, colour::text, kHeadX + 8.0f, sy + 14.0f);
}

} // namespace lg::ui
