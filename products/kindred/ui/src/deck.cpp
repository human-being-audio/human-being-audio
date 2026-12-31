// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The deck's pages: Browse (the list beside the map), each pad's Sample and Envelope, the Pattern with the kit's
// own values, Motion (four modulators, the matrix and the responses) and the kits.
#include "panels.h"

#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/pads.h>
#include <hba/kit/sample_engine.h>
#include <hba/kit/text.h>

#include "kd/ui/engine_laws.h"
#include <kd/pad_envelope.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace kd::ui {
namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::GridLine;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using Page = hba::kit::PageOf<Context>;

constexpr int kPadBase = 1; // then each tab's nine pages, tab by tab
constexpr int kPatternPage = kPadBase + kPadTabCount * kPadCount;
constexpr int kMotionBase = kPatternPage + 1;

// Adds to a page's layout: Page::place chains itself onto onLayout, so a page's own placing must too.
void alsoLayout(Page& p, std::function<void()> fn) {
    auto before = std::move(p.onLayout);
    p.onLayout = [before = std::move(before), fn = std::move(fn)] {
        if (before)
            before();
        fn();
    };
}

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

// ---- Browse

// The sounds as a list: the pinned sound's kin nearest first (with nothing pinned, what the map shows), everything the
// search and filters let through, or the starred. A click plays one, a double-click pins it; Up and Down walk the list
// playing each, Return puts the one selected on the pad; drag one onto a pad; right-click for the rest.
class SoundList final : public visage::Frame, public Live {
  public:
    static constexpr float kRowH = 24.0f, kTop = 22.0f;

    explicit SoundList(Context& ctx) : ctx_(ctx) {
        setName("Sounds");
        setAcceptsKeystrokes(true);
        ctx_.live.push_back(this);
    }
    ~SoundList() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    SoundId selected() const { return selected_; }
    // The row under the pointer, kNoSound for none.
    SoundId hovered() const {
        return hot_ >= 0 && hot_ < static_cast<int>(items_.size()) ? items_[static_cast<std::size_t>(hot_)] : kNoSound;
    }

    void tick() override {
        if (!isDrawing())
            return;
        refresh();
        if (drawKey() != drawn_ || ctx_.model.listening() != kNoSound)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        refresh();
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& m = ctx_.model;
        caption(canvas);
        const float rowH = px(kRowH), top = px(kTop);
        const int first = static_cast<int>(std::floor(scroll_));
        const int rows = visibleRows();
        canvas.saveState();
        canvas.trimClampBounds(0.0f, top, width(), height() - top);
        float maxD = 0.0f;
        for (const auto& n : near_)
            maxD = std::max(maxD, n.distance);
        const Columns col = columns();
        for (int r = 0; r <= rows; ++r) {
            const int index = first + r;
            if (index < 0 || index >= static_cast<int>(items_.size()))
                break;
            const SoundId id = items_[static_cast<std::size_t>(index)];
            const auto* s = m.sound(id);
            if (s == nullptr)
                continue;
            const float y = top + (static_cast<float>(index) - scroll_) * rowH;
            const bool sel = id == selected_, hot = index == hot_, playing = m.listening() == id;
            if (sel || hot) {
                canvas.setColor(sel ? t.inkA(0.075f) : t.inkA(0.04f));
                canvas.roundedRectangle(0.0f, y + px(1.0f), width(), rowH - px(2.0f), px(3.0f));
            }
            const float cy = y + rowH * 0.5f, dot = px(3.2f);
            canvas.setColor(familyColour(s->family));
            if (m.map().offline(id))
                drawCross(canvas, px(8.0f) + dot, cy, dot, px(1.5f), t.alert);
            else
                canvas.circle(px(8.0f), cy - dot, dot * 2.0f);
            if (playing) {
                const float phase = static_cast<float>(std::fmod(ctx_.now * 1.25, 1.0));
                const float rr = dot + px(5.0f) * phase;
                canvas.setColor(familyColour(s->family, 0.6f * (1.0f - phase)));
                canvas.ring(px(8.0f) + dot - rr, cy - rr, rr * 2.0f, std::max(1.0f, px(1.0f)));
            }
            if (col.number > 0.0f)
                tabular(canvas, ctx_, std::to_string(index + 1), col.numberX, y, rowH, 9.5f, 0.38f, Weight::regular,
                        visage::Font::kRight, col.number);
            text(canvas, ctx_, hba::kit::fitText(ctx_, s->name, col.name, 11.5f), col.nameX, y, col.name, rowH, 11.5f,
                 sel ? 1.0f : 0.82f, sel ? Weight::medium : Weight::regular);
            caps(canvas, ctx_, kFamilyNames[std::min<std::size_t>(s->family, kFamilyCount - 1)], col.familyX, y, rowH,
                 0.42f, kFamilySize, visage::Font::kLeft, col.family);
            if (col.wave > 0.0f)
                drawPeaks(canvas, m.soundPeaks(id), 0.0, 1.0, false, col.waveX, y + px(5.0f), col.wave,
                          rowH - px(10.0f), familyColour(s->family, sel ? 0.85f : 0.55f));
            tabular(canvas, ctx_, lengthText(s->seconds), col.lengthX, y, rowH, kLengthSize, 0.55f, Weight::regular,
                    visage::Font::kRight, col.length);
            if (col.bar > 0.0f && maxD > 0.0f) {
                // How near: a short bar, full for the nearest.
                const auto& n = near_[static_cast<std::size_t>(index)];
                const float w = col.bar * std::clamp(1.0f - n.distance / (maxD * 1.15f), 0.08f, 1.0f);
                canvas.setColor(t.inkA(0.12f));
                canvas.rectangle(col.barX, cy - px(1.0f), col.bar, px(2.0f));
                canvas.setColor(t.inkA(0.6f));
                canvas.rectangle(col.barX, cy - px(1.0f), w, px(2.0f));
            }
            if (m.starred(id))
                drawStar(canvas, col.starX, cy, px(4.5f), t.accent);
        }
        canvas.restoreState();
        if (items_.empty())
            text(canvas, ctx_, emptyText(), 0.0f, top + px(30.0f), width(), px(20.0f), 11.5f, 0.4f, Weight::regular,
                 visage::Font::kCenter);
        // Where the list stands in all of it.
        if (static_cast<int>(items_.size()) > rows) {
            const float trackH = height() - top,
                        th = std::max(px(18.0f), trackH * static_cast<float>(rows) / static_cast<float>(items_.size()));
            const float at =
                (trackH - th) * scroll_ / std::max(1.0f, static_cast<float>(items_.size()) - static_cast<float>(rows));
            canvas.setColor(t.inkA(0.14f));
            canvas.roundedRectangle(width() - px(2.0f), top + at, px(2.0f), th, px(1.0f));
        }
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

    void mouseMove(const visage::MouseEvent& e) override { setHot(indexAt(e.position.y)); }
    void mouseExit(const visage::MouseEvent&) override { setHot(-1); }

    void mouseDown(const visage::MouseEvent& e) override {
        if (pressed_ != kNoSound) // a second button while one carries a sound
            return;
        refresh();
        const int index = indexAt(e.position.y);
        pressed_ = index >= 0 ? items_[static_cast<std::size_t>(index)] : kNoSound;
        press_ = e.position;
        moved_ = false;
        if (pressed_ == kNoSound)
            return;
        selected_ = pressed_;
        if (e.shouldTriggerPopup()) {
            showSoundMenu(ctx_, pressed_, *this, e.position);
            pressed_ = kNoSound;
            return;
        }
        button_ = e.button_id;
        if (e.repeatClickCount() >= 2)
            ctx_.model.pin(pressed_, true);
        else
            ctx_.model.listen(pressed_);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (pressed_ == kNoSound)
            return;
        if (std::hypot(e.position.x - press_.x, e.position.y - press_.y) > px(5.0f))
            moved_ = true;
        if (!moved_)
            return;
        ctx_.carried = pressed_;
        ctx_.carryAt = e.windowPosition();
        ctx_.carriedOver = ctx_.padAt ? ctx_.padAt(e.windowPosition()) : -1;
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (pressed_ == kNoSound || (e.button_id != button_ && !e.isCancelled()))
            return;
        const SoundId id = pressed_;
        const int over = ctx_.carriedOver;
        const bool carried = ctx_.carried != kNoSound;
        ctx_.carried = kNoSound;
        ctx_.carriedOver = -1;
        pressed_ = kNoSound;
        if (e.isCancelled() || !carried || id == kNoSound || over < 0)
            return;
        if (ctx_.model.assign(over, id)) {
            ctx_.selectPad(over, false);
            ctx_.audition(over);
        }
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const bool precise = e.precise_wheel_delta_y != e.wheel_delta_y;
        const float rows = precise ? e.precise_wheel_delta_y * 4.0f : e.wheel_delta_y * 3.0f;
        if (rows == 0.0f)
            return false;
        scrollTo(scroll_ - rows);
        return true;
    }

    // Up and Down step and play, Home and End go to the ends, Page Up and Page Down a page at a time; Return puts
    // the selected sound on the pad. S stars it once the keys are in use here: after a click alone a letter is the
    // host's, as on a pad.
    bool keyPress(const visage::KeyEvent& key) override {
        using visage::KeyCode;
        if (key.isMainModifier())
            return false;
        refresh();
        const auto it = std::find(items_.begin(), items_.end(), selected_);
        const int at = it == items_.end() ? -1 : static_cast<int>(it - items_.begin());
        const int last = static_cast<int>(items_.size()) - 1, page = std::max(1, visibleRows() - 1);
        int next = at;
        switch (key.keyCode()) {
        case KeyCode::Up:
            next = at - 1;
            break;
        case KeyCode::Down:
            next = at + 1;
            break;
        case KeyCode::Home:
            next = 0;
            break;
        case KeyCode::End:
            next = last;
            break;
        case KeyCode::PageUp:
            next = at - page;
            break;
        case KeyCode::PageDown:
            next = at < 0 ? page : at + page;
            break;
        case KeyCode::Return:
            focusCue_.keyboardUsed();
            if (selected_ == kNoSound)
                return false;
            if (ctx_.model.assign(ctx_.pad, selected_)) {
                ctx_.audition(ctx_.pad);
            }
            return true;
        case KeyCode::S:
            if (focusCue_.byClick || key.isRepeat() || selected_ == kNoSound)
                return false;
            ctx_.model.star(selected_, !ctx_.model.starred(selected_));
            return true;
        default:
            return false;
        }
        focusCue_.keyboardUsed();
        if (items_.empty())
            return true;
        next = std::clamp(next, 0, last);
        if (next != at) {
            selected_ = items_[static_cast<std::size_t>(next)];
            ctx_.model.listen(selected_);
        }
        reveal(next);
        return true;
    }
    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

  private:
    static constexpr float kFamilySize = 8.5f, kLengthSize = 10.0f;

    // The pinned sound's kin, nearest first, rather than what the map shows.
    bool kin() const { return ctx_.listTab == ListTab::nearby && ctx_.model.pinned() != kNoSound; }

    // Where each of a row's columns starts and how wide it is, from its text measured as it draws at this size: the
    // text keeps a floor (kMinTextPx) the layout does not, so at the smallest sizes a column sized in design pixels
    // would be narrower than its words. The waveform takes what is left.
    struct Columns {
        float numberX = 0, number = 0, nameX = 0, name = 0, familyX = 0, family = 0, waveX = 0, wave = 0, lengthX = 0,
              length = 0, barX = 0, bar = 0, starX = 0;
    };
    Columns columns() const {
        Columns c;
        const float gap = px(8.0f);
        float family = 0.0f;
        for (const auto name : kFamilyNames)
            family = std::max(family, hba::kit::capsWidth(ctx_, name, kFamilySize));
        c.family = std::ceil(family);
        c.length = std::ceil(hba::kit::textWidth(ctx_, "0000 ms", kLengthSize));
        c.number = kin() ? std::ceil(hba::kit::textWidth(ctx_, "00", 9.5f)) : 0.0f;
        c.bar = kin() ? px(30.0f) : 0.0f;
        const float star = px(14.0f);
        float x = px(22.0f);
        c.numberX = x;
        if (c.number > 0.0f)
            x += c.number + gap;
        c.nameX = x;
        const float rest =
            width() - x - (c.family + gap) - (c.length + gap) - (c.bar > 0.0f ? c.bar + gap : 0.0f) - star - gap;
        c.name = std::max(px(60.0f), std::round(rest * 0.52f));
        c.wave = std::max(0.0f, rest - c.name - gap);
        c.familyX = c.nameX + c.name + gap;
        c.waveX = c.familyX + c.family + gap;
        c.lengthX = c.waveX + c.wave + (c.wave > 0.0f ? gap : 0.0f);
        c.barX = c.lengthX + c.length + gap;
        c.starX = width() - px(10.0f);
        return c;
    }

    float px(float v) const { return ctx_.px(v); }
    int visibleRows() const { return std::max(1, static_cast<int>((height() - px(kTop)) / px(kRowH))); }
    int indexAt(float y) const {
        if (y < px(kTop))
            return -1;
        const int i = static_cast<int>(std::floor((y - px(kTop)) / px(kRowH) + scroll_));
        return i >= 0 && i < static_cast<int>(items_.size()) ? i : -1;
    }
    void setHot(int i) {
        if (i != hot_) {
            hot_ = i;
            redraw();
        }
    }
    void scrollTo(float s) {
        const float limit = std::max(0.0f, static_cast<float>(items_.size()) - static_cast<float>(visibleRows()));
        s = std::clamp(s, 0.0f, limit);
        if (s != scroll_) {
            scroll_ = s;
            redraw();
        }
    }
    void reveal(int index) {
        const int rows = visibleRows();
        if (static_cast<float>(index) < scroll_)
            scrollTo(static_cast<float>(index));
        else if (static_cast<float>(index) > scroll_ + static_cast<float>(rows - 1))
            scrollTo(static_cast<float>(index - rows + 1));
    }

    // The list's items for the tab shown, rebuilt only when what they come from changes.
    void refresh() {
        const auto& m = ctx_.model;
        Key k;
        const auto& b = m.browse();
        k(ctx_.listTab)(m.map().revision)(m.pinned())(m.browseRevision());
        switch (ctx_.listTab) {
        case ListTab::nearby:
            k(b.query)(b.families)(b.starredOnly)(b.match)(b.sort)(m.results().size());
            break;
        case ListTab::results:
            k(b.query)(b.families)(b.starredOnly)(b.sort)(m.results().size());
            break;
        case ListTab::starred:
            k(m.starredCount());
            break;
        }
        if (k.value() == source_)
            return;
        // A new pin or another tab starts at the top; anything else keeps the list where it was.
        Key from;
        from(ctx_.listTab)(ctx_.listTab == ListTab::nearby ? m.pinned() : kNoSound);
        const bool fresh = from.value() != origin_;
        origin_ = from.value();
        source_ = k.value();
        items_.clear();
        near_.clear();
        switch (ctx_.listTab) {
        case ListTab::nearby:
            if (kin()) {
                near_ = m.nearby();
                for (const auto& n : near_)
                    items_.push_back(n.sound);
            } else {
                items_ = m.results(); // nothing pinned: what the map shows, in the chosen order
            }
            break;
        case ListTab::results:
            items_ = m.results();
            break;
        case ListTab::starred:
            for (SoundId id = 0; id < m.map().sounds.size(); ++id)
                if (m.starred(id))
                    items_.push_back(id);
            break;
        }
        if (std::find(items_.begin(), items_.end(), selected_) == items_.end())
            selected_ = items_.empty() ? kNoSound : items_.front();
        const float limit = std::max(0.0f, static_cast<float>(items_.size()) - static_cast<float>(visibleRows()));
        scroll_ = fresh ? 0.0f : std::clamp(scroll_, 0.0f, limit);
    }

    std::string emptyText() const {
        if (ctx_.model.map().sounds.empty())
            return "No sounds mapped yet";
        switch (ctx_.listTab) {
        case ListTab::nearby:
            return kin() ? "No kin in view" : "Nothing matches the search";
        case ListTab::results:
            return "Nothing matches the search";
        case ListTab::starred:
        default:
            return "Nothing starred yet";
        }
    }

    void caption(visage::Canvas& canvas) const {
        const auto& m = ctx_.model;
        std::string s;
        switch (ctx_.listTab) {
        case ListTab::nearby:
            if (kin()) {
                s = std::to_string(items_.size()) + " nearest by " +
                    std::string(kMatchNames[static_cast<std::size_t>(m.browse().match)]);
                break;
            }
            [[fallthrough]]; // nothing pinned: the list is what the map shows
        case ListTab::results:
            s = std::to_string(items_.size()) + " shown  \xc2\xb7  " +
                std::string(kSortNames[static_cast<std::size_t>(m.browse().sort)]);
            break;
        case ListTab::starred:
            s = std::to_string(items_.size()) + " starred";
            break;
        }
        caps(canvas, ctx_, s, 0.0f, 0.0f, px(14.0f), 0.45f, 9.0f);
    }

    std::uint64_t drawKey() const {
        Key k;
        k(source_)(selected_)(hot_)(scroll_)(ctx_.model.listening())(ctx_.model.peaksRevision())(
            ctx_.model.starredCount())(width())(height())(ctx_.scale)(ctx_.displayScale())(focusCue_.visible);
        return k.value();
    }

    static void drawStar(visage::Canvas& canvas, float cx, float cy, float r, unsigned colour) {
        visage::Path star;
        for (int i = 0; i < 10; ++i) {
            const float a = 3.14159265f * (static_cast<float>(i) / 5.0f - 0.5f);
            const float rr = i % 2 == 0 ? r : r * 0.45f;
            if (i == 0)
                star.moveTo(cx + rr * std::cos(a), cy + rr * std::sin(a));
            else
                star.lineTo(cx + rr * std::cos(a), cy + rr * std::sin(a));
        }
        star.close();
        canvas.setColor(colour);
        canvas.fill(star);
    }

    Context& ctx_;
    std::vector<SoundId> items_;
    std::vector<Neighbour> near_;
    std::uint64_t source_ = 0, origin_ = 0, drawn_ = 0;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    SoundId selected_ = kNoSound, pressed_ = kNoSound;
    visage::Point press_{};
    float scroll_ = 0.0f;
    int hot_ = -1;
    bool moved_ = false;
    hba::ui::FocusVisibility focusCue_;
};

std::unique_ptr<Page> browsePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BROWSE", [&ctx] {
        const auto* s = ctx.model.sound(ctx.model.pinned());
        return s != nullptr ? s->name : std::string("Nothing pinned");
    });
    Page& p = *page;
    p.setTabs(
        {"Nearby", "Results", "Starred"}, [&ctx] { return static_cast<int>(ctx.listTab); },
        [&ctx](int i) { ctx.listTab = static_cast<ListTab>(i); }, "Sounds shown");
    // The title is the pin, so the page says so while there is one: the card on the right is the selection.
    static constexpr std::string_view kUnpinned = "Pin a sound and its kin line up in the list by how near they sound.";
    static constexpr std::string_view kPinned = "Pinned. Its kin line up in the list by how near they sound.";
    p.setRole(std::string(ctx.model.sound(ctx.model.pinned()) != nullptr ? kPinned : kUnpinned));
    p.choices(
        [] {
            std::vector<std::string> v;
            for (const auto n : kMatchNames)
                v.emplace_back(n);
            return v;
        },
        [&ctx] { return static_cast<int>(ctx.model.browse().match); },
        [&ctx](int i) {
            BrowseState b = ctx.model.browse();
            b.match = static_cast<Match>(i);
            ctx.model.setBrowse(b);
        },
        "NEAR BY", 11.0f, 11.0f);
    p.choices(
        [] {
            std::vector<std::string> v;
            for (const auto n : kSortNames)
                v.emplace_back(n);
            return v;
        },
        [&ctx] { return static_cast<int>(ctx.model.browse().sort); },
        [&ctx](int i) {
            BrowseState b = ctx.model.browse();
            b.sort = static_cast<SortBy>(i);
            ctx.model.setBrowse(b);
        },
        "RESULTS IN", 11.0f, 11.0f);

    auto& list = p.own<SoundList>(ctx);
    ctx.tabFirst[Context::kTabList] = &list;
    p.place(list, kCentreX, kPlotTop, kCentreW, kPlotH);

    // The sound under the pointer (in the list or on the map), else the one the list has selected: its card. Under
    // it, what to do with the selected one; absent while nothing is.
    using Look = hba::kit::TextButton::Look;
    auto& put = p.own<hba::kit::TextButton>(ctx, "Put on pad", [&ctx, &list] {
        if (list.selected() != kNoSound && ctx.model.assign(ctx.pad, list.selected()))
            ctx.audition(ctx.pad);
    });
    auto& pin = p.own<hba::kit::TextButton>(ctx, "Pin", [&ctx, &list] {
        if (list.selected() != kNoSound)
            ctx.model.pin(list.selected(), true);
    });
    auto& star = p.own<hba::kit::TextButton>(ctx, "Star", [&ctx, &list] {
        if (list.selected() != kNoSound)
            ctx.model.star(list.selected(), !ctx.model.starred(list.selected()));
    });
    put.setLook(Look::primary);
    pin.setLook(Look::framed);
    star.setLook(Look::framed);
    constexpr float kCardY = kPlotTop + 22.0f, kButtonsY = kCardY + 124.0f, kButtonH = 28.0f, kGap = 8.0f;
    alsoLayout(p, [&p, &put, &pin, &star] {
        const float half = (kRightW - kGap) * 0.5f;
        put.setBounds(p.px(kRightX), p.px(kButtonsY), p.px(kRightW), p.px(kButtonH));
        pin.setBounds(p.px(kRightX), p.px(kButtonsY + kButtonH + kGap), p.px(half), p.px(kButtonH));
        star.setBounds(p.px(kRightX + half + kGap), p.px(kButtonsY + kButtonH + kGap), p.px(half), p.px(kButtonH));
    });
    const auto shown = [&ctx, &list] {
        const SoundId h = list.hovered() != kNoSound ? list.hovered() : ctx.hovered;
        return h != kNoSound ? h : list.selected();
    };
    p.onTick = [&p, &ctx, &list, &put, &pin, &star, shown, last = std::uint64_t{0},
                said = ctx.model.sound(ctx.model.pinned()) != nullptr]() mutable {
        bool moved = false;
        if (const bool pinned = ctx.model.sound(ctx.model.pinned()) != nullptr; pinned != said) {
            said = pinned;
            p.setRole(std::string(pinned ? kPinned : kUnpinned));
            p.resized();
            moved = true;
        }
        const SoundId s = list.selected();
        const bool any = s != kNoSound;
        for (auto* b : {&put, &pin, &star})
            if (b->isVisible() != any) // Visage redraws on every setVisible(true)
                b->setVisible(any);
        if (any) {
            const PadSound ps = ctx.model.padSound(ctx.pad);
            const auto* sound = ctx.model.sound(s);
            const std::string pad =
                std::to_string(ctx.pad + 1) + " " + std::string(kPadNames[static_cast<std::size_t>(ctx.pad)]);
            const bool there = ps.sound == s;
            put.setLabel(ps.locked ? pad + " is locked"
                         : there   ? "On " + pad
                         : sound   ? "Put " + sound->name + " on " + pad
                                   : "Put on " + pad);
            put.setEnabled(!ps.locked && !there);
            const bool pinned = ctx.model.pinned() == s;
            pin.setLabel(pinned ? "Pinned" : "Pin");
            pin.setEnabled(!pinned);
            star.setLabel(ctx.model.starred(s) ? "Unstar" : "Star");
        }
        Key k;
        k(s)(shown())(ctx.model.map().revision)(ctx.model.peaksRevision())(ctx.model.starred(s))(ctx.model.pinned());
        const bool changed = k.value() != last;
        last = k.value();
        return changed || moved;
    };
    p.onDraw = [&p, &ctx, &list, shown](visage::Canvas& canvas) {
        const SoundId s = shown();
        const bool hovering = s != list.selected();
        caps(canvas, ctx, hovering ? "Under the pointer" : "Selected", p.px(kRightX), p.px(kPlotTop), p.px(14.0f),
             0.45f, 9.0f);
        if (s == kNoSound) {
            text(canvas, ctx, "Nothing selected", p.px(kRightX), p.px(kCardY), p.px(kRightW), p.px(20.0f), 11.5f, 0.4f);
            return;
        }
        drawSoundCard(canvas, ctx, s, p.px(kRightX), p.px(kCardY), p.px(kRightW));
    };
    return page;
}

// ---- A pad

// A pad's pages: one for each of its tabs (kPadTabNames), every one the same grammar. The left column, the values
// beside the picture and their captions come from the parameter table (kd/params.h), each field named as the host
// names it less the pad's role, so a tab is its PadTabSpec and its picture.
std::string padTitle(int pad) {
    return std::to_string(pad + 1) + "  " + std::string(kPadNames[static_cast<std::size_t>(pad)]);
}

// A pad's field as the host names it, less the pad's role: "Kick level" is "level".
std::string fieldName(int pad, PadField field) {
    const std::string name(spec(padParam(pad, field)).name);
    const std::string role = std::string(kPadNames[static_cast<std::size_t>(pad)]) + " ";
    return name.starts_with(role) ? name.substr(role.size()) : name;
}
std::string fieldCaption(int pad, PadField field) {
    std::string s = fieldName(pad, field);
    for (auto& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
std::string fieldLabel(int pad, PadField field) {
    std::string s = fieldName(pad, field);
    if (!s.empty())
        s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

// Whether a field plays as the pad is set: the loop's start only on a Loop pad.
bool fieldPlays(Model& model, int pad, PadField field) {
    const auto choice = [&](PadField f) { return std::lround(model.get(padParam(pad, f))); };
    switch (field) {
    case PadField::loop:
        return choice(PadField::mode) == static_cast<long>(PadMode::loop);
    default:
        return true;
    }
}

// The region handles sit on the file as it lies and store where they put the region as played, through the routes,
// as Diptych's do: a reversed pad's Start lies at the file's right of its End.
void throughRoutesX(Context& ctx, Graph::Handle& h, int pad, ParamId id, float y) {
    h.place = [&ctx, pad, id, y](bool played) {
        const float v = played ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
        const double at = onFile(static_cast<double>(std::clamp(v, 0.0f, 1.0f)), ctx.model.reversed(pad, played));
        return visage::Point{static_cast<float>(at), y};
    };
    h.pick = [&ctx, pad, id](visage::Point unit) {
        const double at = onFile(static_cast<double>(std::clamp(unit.x, 0.0f, 1.0f)), ctx.model.reversed(pad, false));
        ctx.model.set(id, ctx.model.throughRoutes(id, at));
    };
}

// Visage walks up from the frame under the pointer to find a file target. Keep the graph itself in
// charge of mouse, keyboard and modulation gestures, and accept files only inside its bounds.
class SampleTarget final : public PadFileTarget {
  public:
    SampleTarget(Context& ctx, int pad) : PadFileTarget(ctx, pad), graph(ctx) { addChild(&graph); }
    void resized() override { graph.setBounds(0.0f, 0.0f, width(), height()); }
    Graph graph;
};

void sampleTab(Page& page, Context& ctx, int pad) {
    auto& output = page.own<hba::kit::Chooser>(ctx, padParam(pad, PadField::output), "OUTPUT");
    page.place(output, kLeftX + 150.0f, 162.0f, 154.0f, 22.0f);
    auto& load = page.own<hba::kit::TextButton>(ctx, "Load sample", [&ctx, pad] { ctx.model.chooseSample(pad); });
    load.setLook(hba::kit::TextButton::Look::framed);
    page.place(load, kLeftX, 227.0f, 134.0f, 28.0f);
    if (ctx.model.mpe && ctx.model.setMpe) {
        auto& mpe = page.own<hba::kit::SessionChooser>(
            ctx, "MPE", [] { return 2; }, [](int i) { return std::string(i ? "On" : "Off"); },
            [&ctx] { return ctx.model.mpe() ? 1 : 0; }, [&ctx](int i) { ctx.model.setMpe(i != 0); },
            "All pads. Play different pads on channels 2–16. Bend each hit, press for detail and slide for colour. "
            "Lift faster for a shorter Gate or Loop release. Channel 1 controls the whole MIDI kit.");
        page.place(mpe, kLeftX + 150.0f, 230.0f, 134.0f, 22.0f);
    }
    page.onTick = [&ctx, &load, pad] {
        load.setEnabled(!ctx.model.padSound(pad).locked);
        return false;
    };
    auto& target = page.own<SampleTarget>(ctx, pad);
    page.place(target, kCentreX, kPlotTop, kCentreW, kPlotH);
    auto& g = target.graph;
    const auto id = [pad](PadField f) { return padParam(pad, f); };
    // The file as it lies, with the part a hit plays lit as the engine plays it (kd::padRegion), its loop on a Loop
    // pad, the play head while it sounds, and the region's three points as handles, all where they fall on the file
    // whichever way the pad plays.
    g.setInsets(6.0f, 26.0f, 6.0f, 18.0f);
    Graph::Handle start = hba::kit::handleX(ctx.model, "Start", id(PadField::start));
    throughRoutesX(ctx, start, pad, id(PadField::start), 0.06f);
    g.addHandle(std::move(start));
    Graph::Handle end = hba::kit::handleX(ctx.model, "End", id(PadField::end));
    throughRoutesX(ctx, end, pad, id(PadField::end), 0.06f);
    g.addHandle(std::move(end));
    Graph::Handle loop = hba::kit::handleX(ctx.model, "Loop", id(PadField::loop));
    throughRoutesX(ctx, loop, pad, id(PadField::loop), 0.94f);
    loop.shown = [&ctx, pad] { return fieldPlays(ctx.model, pad, PadField::loop); };
    g.addHandle(std::move(loop));
    g.watch = [&ctx, pad] {
        const PadSound s = ctx.model.padSound(pad);
        Key k;
        k(s.sound)(s.name)(s.family)(s.unavailable)(s.missing)(s.loading)(ctx.model.peaksRevision())(
            ctx.model.padPeaks(pad).bins())(ctx.model.visuals().padPosition[static_cast<std::size_t>(pad)])(
            ctx.model.reversed(pad));
        k(ctx.filePad == pad)(ctx.fileName)(s.locked);
        return k.asFloat();
    };
    g.animate = [&ctx, pad] {
        return ctx.model.sounding() || ctx.model.visuals().padPosition[static_cast<std::size_t>(pad)] >= 0.0f;
    };
    g.onPaint = [&ctx, pad](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const PadSound s = ctx.model.padSound(pad);
        if (ctx.filePad == pad && !s.locked) {
            const float y = graph.plotY() + graph.plotH() * 0.5f;
            caps(canvas, ctx, "Load source on pad " + std::to_string(pad + 1), graph.plotX(), y - graph.px(21.0f),
                 graph.px(16.0f), 1.0f, 9.5f, visage::Font::kCenter, graph.plotW(), t.accent);
            text(canvas, ctx, hba::kit::fitText(ctx, ctx.fileName, graph.plotW(), 13.0f), graph.plotX(), y,
                 graph.plotW(), graph.px(22.0f), 13.0f, 0.95f, Weight::regular, visage::Font::kCenter);
            return;
        }
        if (s.missing || s.unavailable || s.loading) {
            const auto message = s.missing       ? "Missing sample. Open the map that holds it."
                                 : s.unavailable ? "Sample unavailable. Restore the file and retry."
                                                 : "Loading sample";
            const float y = graph.plotY() + graph.plotH() * 0.5f;
            caps(canvas, ctx, message, graph.plotX(), y - graph.px(21.0f), graph.px(16.0f), 1.0f, 9.5f,
                 visage::Font::kCenter, graph.plotW(), s.loading ? t.accent : t.alert);
            text(canvas, ctx, hba::kit::fitText(ctx, s.name, graph.plotW(), 13.0f), graph.plotX(), y, graph.plotW(),
                 graph.px(22.0f), 13.0f, 0.95f, Weight::regular, visage::Font::kCenter);
            return;
        }
        if (s.empty()) {
            text(canvas, ctx,
                 s.locked ? "Unlock this pad to load a sound" : "Drop an audio file here or click a sound on the map",
                 graph.plotX(), graph.plotY() + graph.plotH() * 0.5f - graph.px(10.0f), graph.plotW(), graph.px(20.0f),
                 11.5f, 0.4f, Weight::regular, visage::Font::kCenter);
            return;
        }
        const Region r = ctx.model.playedRegion(pad);
        const FileRegion f = fileRegion(r, ctx.model.reversed(pad));
        const auto mode = padMode(ctx.model.playedParams(), pad);
        const bool reverse = f.reverse;
        const auto& played = ctx.model.playedParams();
        const auto engine = padEngine(played, pad);
        const Reading reading = readSpeed(engine, padTune(played, pad), padSpeed(played, pad));
        // At Speed 0 the head holds: Classic's tape stops, the other engines freeze the sound at Start.
        const std::string plays = reading.step > 1.0e-6
                                      ? "PLAYS " + lengthText(s.seconds * (r.end - r.start) / reading.step)
                                      : std::string(engine == PadEngine::classic ? "STOPPED" : "FROZEN");
        char buf[160];
        std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  %s  \xc2\xb7  %s%s", s.name.c_str(),
                      lengthText(s.seconds).c_str(), plays.c_str(), reverse ? "  BACKWARDS" : "");
        hba::kit::drawCaption(canvas, graph, buf);

        // Seconds of the file along the bottom.
        const float th = std::max(1.0f, graph.px(1.0f));
        // Labels at least 56 px apart, at a round step.
        const double least = s.seconds * static_cast<double>(graph.px(56.0f) / std::max(1.0f, graph.plotW()));
        double step = 60.0;
        for (const double n : {0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0})
            if (n >= least) {
                step = n;
                break;
            }
        for (double at = step; at < s.seconds - step * 0.3; at += step) {
            const float x = graph.toX(static_cast<float>(at / s.seconds));
            vline(canvas, x, graph.plotY(), graph.plotH(), th, t.inkA(0.05f));
            char lab[16];
            std::snprintf(lab, sizeof lab, step < 0.1 ? "%.2f" : step < 1.0 ? "%.1f" : "%.0f", at);
            tabular(canvas, ctx, lab, x - graph.px(20.0f), graph.plotY() + graph.plotH() + graph.px(3.0f),
                    graph.px(12.0f), 8.5f, 0.35f, Weight::regular, visage::Font::kCenter, graph.px(40.0f));
        }
        const Peaks peaks = ctx.model.padPeaks(pad);
        const unsigned colour = familyColour(s.family);
        const float x = graph.plotX(), y = graph.plotY() + graph.px(14.0f), w = graph.plotW(),
                    h = graph.plotH() - graph.px(28.0f);
        hline(canvas, x, y + h * 0.5f, w, th, t.inkA(0.08f));
        drawPeaks(canvas, peaks, 0.0, 1.0, false, x, y, w, h, t.inkA(0.14f));
        const float lo = graph.toX(static_cast<float>(f.lo)), hi = graph.toX(static_cast<float>(f.hi));
        canvas.setColor(hba::ui::colour::withAlpha(colour, 0.06f));
        canvas.rectangle(lo, graph.plotY(), hi - lo, graph.plotH());
        if (mode == PadMode::loop) {
            const float l0 = graph.toX(static_cast<float>(f.loopLo)), l1 = graph.toX(static_cast<float>(f.loopHi));
            canvas.setColor(hba::ui::colour::withAlpha(colour, 0.08f));
            canvas.rectangle(l0, graph.plotY(), l1 - l0, graph.plotH());
            caps(canvas, ctx, "Loop", l0 + graph.px(5.0f), graph.plotY() + graph.plotH() - graph.px(15.0f),
                 graph.px(12.0f), 0.5f, 8.0f);
        }
        canvas.saveState();
        canvas.trimClampBounds(lo, graph.plotY(), std::max(1.0f, hi - lo), graph.plotH());
        drawPeaks(canvas, peaks, 0.0, 1.0, false, x, y, w, h, hba::ui::colour::withAlpha(colour, 0.92f));
        canvas.restoreState();
        vline(canvas, graph.toX(static_cast<float>(f.start)), graph.plotY(), graph.plotH(), th, t.inkA(0.5f));
        vline(canvas, graph.toX(static_cast<float>(f.end)), graph.plotY(), graph.plotH(), th, t.inkA(0.3f));
        if (reverse) { // which way it plays: from Start, at the region's right, leftward
            const float ay = graph.plotY() + graph.px(6.0f), s6 = graph.px(4.0f), ax = hi - graph.px(8.0f);
            canvas.setColor(t.inkA(0.6f));
            canvas.triangle(ax, ay - s6, ax, ay + s6, ax - s6 * 1.4f, ay);
        }
        const float at = ctx.model.visuals().padPosition[static_cast<std::size_t>(pad)];
        if (at >= 0.0f && at <= 1.0f)
            vline(canvas, graph.toX(at), graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.4f)), t.ink);
    };
}

// A hit's amplitude envelope, drawn in true time on an axis that holds still while a handle is held, by the law the
// engine plays (kd/pad_envelope.h) and only as the pad's mode plays it. A Gate or Loop pad, and a one shot whose head
// does not move, sustains while its key is down, drawn as a stretch marked Held, then releases; any other one shot
// lasts its region at its speed and releases so that the release ends at End.
struct EnvelopeAxis {
    double seconds = 1.0; // the whole axis
    double held = 0.2;    // the stretch drawn for a key held down
};

double niceSeconds(double s) {
    for (const double n : {0.05, 0.1,  0.2,  0.3,  0.5,  0.75, 1.0,  1.5,  2.0,   3.0,   4.0,  6.0,
                           8.0,  10.0, 15.0, 20.0, 30.0, 45.0, 60.0, 90.0, 120.0, 180.0, 300.0})
        if (s <= n)
            return n;
    return 600.0;
}

// The seconds between the time axis's labels: the first that leaves no more than eight.
double labelStep(double seconds) {
    for (const double n : {0.05, 0.1, 0.2, 0.5, 1.0, 2.0, 5.0, 10.0, 20.0, 30.0, 60.0})
        if (seconds / n <= 8.0)
            return n;
    return 120.0;
}

// What a pad's envelope is drawn from: its stages in seconds and when it is let go, `held` drawn for a key held down.
struct EnvelopeDrawn {
    envelope::Shape shape;
    envelope::LetGo go;
    bool keyed = false; // let go by its key
    double end = 0.0;   // where it falls silent
};
EnvelopeDrawn envelopeDrawn(const Params& p, int pad, const PadSound& sound, double held) {
    const auto at = [&](PadField f) { return static_cast<double>(p[padParam(pad, f)]); };
    EnvelopeDrawn e;
    e.shape = {at(PadField::attack) * 0.001, at(PadField::hold) * 0.001, at(PadField::decay) * 0.001,
               at(PadField::sustain), at(PadField::release) * 0.001};
    const double up = e.shape.attack + e.shape.hold + e.shape.decay + held;
    if (padMode(p, pad) == PadMode::oneShot) {
        const double step = readSpeed(padEngine(p, pad), padTune(p, pad), padSpeed(p, pad)).step;
        // An empty pad plays nothing: it is drawn as long as its stages.
        double played = up + e.shape.release;
        if (!sound.empty() && sound.seconds > 0.0) {
            const auto r = padRegion(p, pad, sound.frames);
            played = step > 0.0 ? (r.end - r.start) * sound.seconds / step : 0.0;
        }
        if (played > 0.0) {
            e.go = envelope::oneShot(e.shape, played);
            e.end = played;
            return e;
        }
    }
    e.keyed = true;
    e.go = envelope::byKey(e.shape, up);
    e.end = up + e.shape.release;
    return e;
}

void envelopePicture(Graph& g, Context& ctx, int pad) {
    const auto id = [pad](PadField f) { return padParam(pad, f); };
    g.setInsets(30.0f, 26.0f, 10.0f, 18.0f);
    const auto axis = std::make_shared<EnvelopeAxis>();
    const auto drawn = [&ctx, pad, axis](bool played) {
        return envelopeDrawn(played ? ctx.model.playedParams() : ctx.model.restParams(), pad, ctx.model.padSound(pad),
                             axis->held);
    };
    // Laid out wherever a handle is placed (a press finds its handle before anything is drawn), held while one moves.
    const auto refreshAxis = [axis, drawn, &g] {
        if (g.held())
            return;
        const auto& s = drawn(false).shape;
        axis->held = std::max(0.02, (s.attack + s.hold + s.decay + s.release) * 0.22);
        axis->seconds = niceSeconds(drawn(false).end * 1.08);
    };
    const auto u = [axis](double s) { return static_cast<float>(s / axis->seconds); };
    const auto store = [&ctx, id](PadField f, double seconds) {
        const auto pid = id(f);
        const auto& sp = spec(pid);
        const double v = std::clamp(seconds * 1000.0, static_cast<double>(sp.min), static_cast<double>(sp.max));
        ctx.model.set(pid, ctx.model.throughRoutes(pid, v));
    };

    // Hold before Attack: where they meet (both 0 at rest), the press takes Hold, which pulls the two apart; Attack
    // following it would never let them part.
    Graph::Handle hold = hba::kit::handleX(ctx.model, "Hold", id(PadField::hold));
    hold.place = [drawn, u, refreshAxis](bool played) {
        refreshAxis();
        const auto& s = drawn(played).shape;
        return visage::Point{u(s.attack + s.hold), 1.0f};
    };
    hold.pick = [axis, store, drawn](visage::Point unit) {
        store(PadField::hold, unit.x * axis->seconds - drawn(false).shape.attack);
    };
    g.addHandle(std::move(hold));
    Graph::Handle attack = hba::kit::handleX(ctx.model, "Attack", id(PadField::attack));
    attack.place = [drawn, u, refreshAxis](bool played) {
        refreshAxis();
        return visage::Point{u(drawn(played).shape.attack), 1.0f};
    };
    attack.pick = [axis, store](visage::Point unit) { store(PadField::attack, unit.x * axis->seconds); };
    g.addHandle(std::move(attack));
    Graph::Handle decay = hba::kit::handle(ctx.model, "Decay", id(PadField::decay), id(PadField::sustain));
    decay.place = [drawn, u, refreshAxis](bool played) {
        refreshAxis();
        const auto& s = drawn(played).shape;
        return visage::Point{u(s.attack + s.hold + s.decay), static_cast<float>(s.sustain)};
    };
    decay.pick = [&ctx, id, axis, store, drawn](visage::Point unit) {
        const auto& s = drawn(false).shape;
        store(PadField::decay, unit.x * axis->seconds - s.attack - s.hold);
        const auto sid = id(PadField::sustain);
        ctx.model.set(sid, ctx.model.throughRoutes(sid, static_cast<double>(std::clamp(unit.y, 0.0f, 1.0f))));
    };
    g.addHandle(std::move(decay));
    // Where the release ends, for a pad its key lets go; where it starts, for a one shot whose release ends at End.
    Graph::Handle release = hba::kit::handleX(ctx.model, "Release", id(PadField::release));
    release.place = [drawn, u, refreshAxis](bool played) {
        refreshAxis();
        const auto e = drawn(played);
        if (e.keyed)
            return visage::Point{u(e.end), 0.0f};
        return visage::Point{u(e.go.at), static_cast<float>(envelope::unreleased(e.shape, e.go.at))};
    };
    release.pick = [axis, store, drawn](visage::Point unit) {
        const auto e = drawn(false);
        const double x = unit.x * axis->seconds;
        store(PadField::release, e.keyed ? x - e.go.at : e.end - x);
    };
    g.addHandle(std::move(release));

    const auto trace = std::make_shared<hba::kit::Trace>();
    const auto ghost = std::make_shared<hba::kit::Trace>();
    g.onPaint = [&ctx, axis, drawn, refreshAxis, trace, ghost](visage::Canvas& canvas, Graph& graph) {
        refreshAxis();
        const auto rest = drawn(false);
        hba::kit::drawCaption(canvas, graph,
                              rest.keyed ? "LEVEL  \xc2\xb7  SECONDS"
                                         : "LEVEL  \xc2\xb7  SECONDS  \xc2\xb7  THE RELEASE ENDS AT END");
        std::vector<GridLine> xs;
        const double step = labelStep(axis->seconds);
        for (double at = 0.0; at <= axis->seconds + 1e-9; at += step) {
            char lab[16];
            std::snprintf(lab, sizeof lab, step < 0.1 ? "%.2f" : step < 1.0 ? "%.1f" : "%.0f", at);
            xs.push_back({static_cast<float>(at), lab, false});
        }
        const Axis time{0.0f, static_cast<float>(axis->seconds)}, level{0.0f, 1.0f};
        hba::kit::drawGrid(canvas, graph, time, xs, level, {{0.0f, "0", false}, {0.5f, "", false}, {1.0f, "1", false}});
        const auto curve = [&](const EnvelopeDrawn& e) {
            std::array<float, 240> v{};
            for (std::size_t i = 0; i < v.size(); ++i) {
                const double x = axis->seconds * static_cast<double>(i) / static_cast<double>(v.size() - 1);
                v[i] = static_cast<float>(envelope::level(e.shape, e.go, x));
            }
            return v;
        };
        if (graph.sounding()) {
            ghost->set(curve(rest), 0.0f, 1.0f);
            ghost->draw(canvas, graph, hba::kit::Trace::Look::ghost);
        }
        trace->set(curve(graph.sounding() ? drawn(true) : rest), 0.0f, 1.0f);
        trace->draw(canvas, graph, hba::kit::Trace::Look::light, 0.0f);
        const float labelY = graph.plotY() + graph.plotH() - graph.px(14.0f);
        if (rest.keyed) {
            // While the key is down: Sustain, for as long as it is held.
            const float x0 = graph.toX(static_cast<float>((rest.go.at - axis->held) / axis->seconds));
            const float x1 = graph.toX(static_cast<float>(rest.go.at / axis->seconds));
            caps(canvas, ctx, "Held", x0, labelY, graph.px(12.0f), 0.38f, 8.0f, visage::Font::kCenter, x1 - x0);
        } else {
            const float x = graph.toX(static_cast<float>(rest.end / axis->seconds));
            vline(canvas, x, graph.plotY(), graph.plotH(), std::max(1.0f, graph.px(1.0f)), ctx.theme.inkA(0.35f));
            const float w = graph.px(40.0f);
            caps(canvas, ctx, "End", x - w - graph.px(4.0f), labelY, graph.px(12.0f), 0.38f, 8.0f, visage::Font::kRight,
                 w);
        }
    };
}

// ---- A pad's engine

// The Engine tab: the chosen engine's picture as its control, and only what that engine reads (kd::engineReads):
// its values beside the picture, its choices down the left. Classic reads none of them and says what it does.
namespace engines = hba::kit::engines;

engines::Wave waveOf(const Peaks& peaks) {
    engines::Wave w;
    const std::size_t bins = peaks.bins();
    w.low.resize(bins);
    w.high.resize(bins);
    for (std::size_t i = 0; i < bins; ++i) {
        w.low[i] = peaks.minMax[2 * i];
        w.high[i] = peaks.minMax[2 * i + 1];
    }
    return w;
}

void classicPicture(Graph& g, Context& ctx) {
    g.setInsets(6.0f, 26.0f, 6.0f, 18.0f);
    g.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        hba::kit::drawCaption(canvas, graph, "CLASSIC  \xc2\xb7  TAPE");
        const float y = graph.plotY() + graph.plotH() * 0.5f;
        text(canvas, ctx, "Classic reads the sound as tape: Speed carries its pitch with it.", graph.plotX(),
             y - graph.px(22.0f), graph.plotW(), graph.px(20.0f), 11.5f, 0.55f, Weight::regular, visage::Font::kCenter);
        text(canvas, ctx, "Granular, Additive and Spectral resynthesise it, keeping Speed and Tune apart.",
             graph.plotX(), y + graph.px(2.0f), graph.plotW(), graph.px(20.0f), 11.5f, 0.38f, Weight::regular,
             visage::Font::kCenter);
    };
}

void engineTab(Page& p, Context& ctx, int pad) {
    const auto id = [pad](PadField f) { return static_cast<int>(padParam(pad, f)); };
    // The region on the file as it lies, its loop on a Loop pad, and the pitch the engine reads it at.
    const auto sound = [&ctx, pad] {
        const PadSound s = ctx.model.padSound(pad);
        const FileRegion f = ctx.model.playedFileRegion(pad);
        const auto& played = ctx.model.playedParams();
        const bool looped = padMode(played, pad) == PadMode::loop;
        return engines::Sound{.seconds = s.empty() ? 0.0 : s.seconds,
                              .start = static_cast<float>(f.start),
                              .end = static_cast<float>(f.end),
                              .loop = looped ? static_cast<float>(f.loop) : -1.0f,
                              .head = ctx.model.visuals().padPosition[static_cast<std::size_t>(pad)],
                              .pitch =
                                  readSpeed(padEngine(played, pad), padTune(played, pad), padSpeed(played, pad)).pitch};
    };
    const auto analysed = [&ctx, pad] {
        const PadSound s = ctx.model.padSound(pad);
        Key k;
        k(s.sound)(s.name)(ctx.model.analysisRevision());
        return k.asFloat();
    };

    engines::GranularSetup granular;
    granular.size = id(PadField::size);
    granular.spacing = id(PadField::spacing);
    granular.taps = id(PadField::taps);
    granular.density = id(PadField::density);
    granular.taper = id(PadField::taper);
    granular.sound = sound;
    granular.grains = [&ctx, pad] { return ctx.model.padGrains(pad); };
    granular.tapShares = [&ctx, pad] { return ctx.model.padTapShares(pad); };
    granular.wave = [&ctx, pad] { return waveOf(ctx.model.padPeaks(pad)); };
    granular.key = [&ctx, pad] {
        const PadSound s = ctx.model.padSound(pad);
        Key k;
        k(s.sound)(s.name)(ctx.model.peaksRevision())(ctx.model.padPeaks(pad).bins());
        return k.asFloat();
    };
    granular.tapSeconds = laws::tapSeconds;
    granular.tapGain = laws::tapGain;
    granular.grainSeconds = laws::grainSeconds;
    granular.window = laws::grainWindow;

    engines::AdditiveSetup additive;
    additive.partials = id(PadField::partials);
    additive.shift = id(PadField::shift);
    additive.sound = sound;
    additive.model = [&ctx, pad] { return ctx.model.padPartials(pad); };
    additive.key = analysed;

    engines::SpectralSetup spectral;
    spectral.low = id(PadField::low);
    spectral.high = id(PadField::high);
    spectral.sift = id(PadField::sift);
    spectral.comb = id(PadField::comb);
    spectral.formant = id(PadField::formant);
    spectral.sound = sound;
    spectral.spectrum = [&ctx, pad] { return ctx.model.padSpectrum(pad); };
    spectral.key = analysed;
    spectral.live = [&ctx, pad] { return ctx.model.padLevels(pad); };
    spectral.siftGain = laws::siftGain;
    spectral.bandGain = laws::bandGain;
    spectral.combGain = laws::combGain;
    spectral.hue = kHue;

    // One picture, and one set of values and choices, for each engine, in PadEngine's order.
    struct Shown {
        std::vector<visage::Frame*> frames;
    };
    auto shown = std::make_shared<std::array<Shown, 4>>();
    Graph& classic = p.display();
    classicPicture(classic, ctx);
    (*shown)[0].frames.push_back(&classic);
    visage::Frame* pictures[] = {&p.own<engines::GranularPicture>(ctx, std::move(granular)),
                                 &p.own<engines::AdditivePicture>(ctx, std::move(additive)),
                                 &p.own<engines::SpectralPicture>(ctx, std::move(spectral))};
    for (int e = 1; e < 4; ++e) {
        visage::Frame& picture = *pictures[e - 1];
        p.place(picture, kCentreX, kPlotTop, kCentreW, kPlotH);
        auto& mine = (*shown)[static_cast<std::size_t>(e)].frames;
        mine.push_back(&picture);
        std::vector<hba::kit::Chooser*> choosers;
        int value = 0;
        for (int f = kPadOwnFieldCount; f < kPadFieldCount; ++f) {
            const auto field = static_cast<PadField>(f);
            if (!engineReads(static_cast<PadEngine>(e), field))
                continue;
            if (spec(padParam(pad, field)).kind == ParamKind::continuous) {
                auto& tape = p.valueAt(padParam(pad, field), fieldCaption(pad, field).c_str(), value % 2, value / 2);
                mine.push_back(&tape);
                ++value;
            } else {
                choosers.push_back(&p.own<hba::kit::Chooser>(ctx, padParam(pad, field), fieldCaption(pad, field)));
                mine.push_back(choosers.back());
            }
        }
        if (!choosers.empty())
            alsoLayout(p, [&p, choosers] {
                constexpr float kGap = 16.0f;
                const auto n = static_cast<float>(choosers.size());
                const float w = (kLeftW - kGap * (n - 1.0f)) / n, y = p.leftBottom() + p.px(2.0f);
                for (std::size_t i = 0; i < choosers.size(); ++i)
                    choosers[i]->setBounds(p.px(kLeftX + static_cast<float>(i) * (w + kGap)), y, p.px(w), p.px(22.0f));
            });
    }
    // Only the chosen engine's show.
    const auto show = [&ctx, pad, shown](int& showing) {
        const int e = static_cast<int>(padEngine(ctx.model.restParams(), pad));
        if (e == showing)
            return false;
        showing = e;
        for (int i = 0; i < 4; ++i)
            for (auto* frame : (*shown)[static_cast<std::size_t>(i)].frames)
                frame->setVisible(i == e);
        return true;
    };
    int first = -1;
    show(first);
    auto before = std::move(p.onTick);
    p.onTick = [before = std::move(before), show, showing = first]() mutable {
        const bool dirty = before && before();
        return show(showing) || dirty;
    };
}

struct PadTabSpec {
    std::string_view role;
    std::vector<PadField> tokens;   // choice rows down the left
    std::vector<PadField> toggles;  // under them
    std::vector<PadField> choosers; // side by side under those
    std::vector<PadField> values;   // beside the picture, two to a row
    void (*picture)(Graph&, Context&, int pad) = nullptr;
    // A tab whose page is more than a picture and its values composes the rest itself.
    void (*compose)(Page&, Context&, int pad) = nullptr;
};

const PadTabSpec& padTabSpec(PadTab tab) {
    static const std::array<PadTabSpec, kPadTabCount> specs{{
        {"What a hit plays, at what pitch and length.",
         {PadField::mode},
         {PadField::reverse},
         {PadField::choke, PadField::bus},
         {PadField::level, PadField::pan, PadField::tune, PadField::speed, PadField::start, PadField::end,
          PadField::loop, PadField::fade},
         nullptr,
         sampleTab},
        {"How each hit swells and dies away.",
         {PadField::mode},
         {},
         {},
         {PadField::attack, PadField::hold, PadField::decay, PadField::sustain, PadField::release, PadField::level},
         envelopePicture},
        {"How the pad reads its sound: as tape, or resynthesised so Speed and Tune part.",
         {PadField::engine},
         {},
         {},
         {},
         nullptr,
         engineTab},
    }};
    return specs[static_cast<std::size_t>(tab)];
}

std::unique_ptr<Page> padPage(Context& ctx, int pad, PadTab tab) {
    const PadTabSpec& spec = padTabSpec(tab);
    auto page = std::make_unique<Page>(ctx, "PAD", [pad] { return padTitle(pad); });
    Page& p = *page;
    std::vector<std::string> tabs;
    for (const auto name : kPadTabNames)
        tabs.emplace_back(name);
    p.setTabs(
        std::move(tabs), [&ctx] { return static_cast<int>(ctx.padTab); },
        [&ctx](int i) { ctx.padTab = static_cast<PadTab>(i); }, "Pad page");
    p.setRole(std::string(spec.role));
    for (const auto f : spec.tokens)
        p.tokens(padParam(pad, f), fieldCaption(pad, f).c_str(), 11.5f, 12.0f);
    for (const auto f : spec.toggles)
        p.toggle(padParam(pad, f), fieldLabel(pad, f).c_str());
    if (!spec.choosers.empty()) {
        std::vector<hba::kit::Chooser*> choosers;
        for (const auto f : spec.choosers)
            choosers.push_back(&p.own<hba::kit::Chooser>(ctx, padParam(pad, f), fieldCaption(pad, f)));
        alsoLayout(p, [&p, choosers] {
            constexpr float kGap = 16.0f;
            const auto n = static_cast<float>(choosers.size());
            const float w = (kLeftW - kGap * (n - 1.0f)) / n, y = p.leftBottom() + p.px(2.0f);
            for (std::size_t i = 0; i < choosers.size(); ++i)
                choosers[i]->setBounds(p.px(kLeftX + static_cast<float>(i) * (w + kGap)), y, p.px(w), p.px(22.0f));
        });
    }
    if (spec.picture)
        spec.picture(p.display(), ctx, pad);
    if (spec.compose)
        spec.compose(p, ctx, pad);
    for (std::size_t i = 0; i < spec.values.size(); ++i) {
        const PadField f = spec.values[i];
        auto& tape =
            p.valueAt(padParam(pad, f), fieldCaption(pad, f).c_str(), static_cast<int>(i % 2), static_cast<int>(i / 2));
        tape.setRelevant([&ctx, pad, f] { return fieldPlays(ctx.model, pad, f); });
    }
    return page;
}

// ---- The pattern

// Sixteen steps for each pad in the variation being edited: a press sets a step (and a drag along the row sets the
// ones it crosses the same way); a drag up or down on a step sets its velocity. The step playing is lit.
class PatternGrid final : public visage::Frame, public Live {
  public:
    static constexpr float kLabelW = 78.0f, kHeadH = 18.0f;
    static constexpr std::uint8_t kDefaultVelocity = 100;

    explicit PatternGrid(Context& ctx) : ctx_(ctx) {
        setName("Pattern steps");
        ctx_.live.push_back(this);
    }
    ~PatternGrid() override {
        if (editing_)
            ctx_.model.endPatternEdit();
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (isDrawing() && drawKey() != drawn_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawn_ = drawKey();
        const auto& t = ctx_.theme;
        const auto& m = ctx_.model;
        const auto& v = m.visuals();
        const auto& steps = m.pattern().variations[static_cast<std::size_t>(ctx_.variation)];
        const float cellW = cellWidth(), rowH = rowHeight(), x0 = labelW(), y0 = px(kHeadH);
        const float gap = std::max(1.0f, px(2.0f)), r = px(2.5f);
        for (int s = 0; s < kSteps; ++s)
            tabular(canvas, ctx_, std::to_string(s + 1), x0 + cellW * static_cast<float>(s), 0.0f, px(14.0f), 8.5f,
                    s % 4 == 0 ? 0.5f : 0.25f, Weight::regular, visage::Font::kCenter, cellW);
        const bool live = v.playing && v.variation == ctx_.variation && v.step >= 0;
        if (live) {
            canvas.setColor(t.inkA(0.06f));
            canvas.roundedRectangle(x0 + cellW * static_cast<float>(v.step), y0 - px(2.0f), cellW - gap,
                                    rowH * kPadCount + px(2.0f), r);
        }
        for (int p = 0; p < kPadCount; ++p) {
            const PadSound ps = m.padSound(p);
            const float y = y0 + rowH * static_cast<float>(p);
            const bool sel = p == ctx_.pad;
            tabular(canvas, ctx_, std::to_string(p + 1), 0.0f, y, rowH, 9.5f, sel ? 0.9f : 0.4f, Weight::semibold,
                    visage::Font::kLeft, 0.0f, sel ? t.accent : hba::kit::kInk);
            text(canvas, ctx_, std::string(kPadNames[static_cast<std::size_t>(p)]), nameX(), y, x0 - nameX() - px(4.0f),
                 rowH, 10.5f, sel ? 0.95f : 0.62f);
            const unsigned colour = ps.empty() ? t.inkA(0.6f) : familyColour(ps.family);
            for (int s = 0; s < kSteps; ++s) {
                const float x = x0 + cellW * static_cast<float>(s);
                const auto vel = steps[static_cast<std::size_t>(p)][static_cast<std::size_t>(s)];
                const float cw = cellW - gap, ch = rowH - gap;
                if (vel == 0) {
                    canvas.setColor(t.inkA(s % 4 == 0 ? 0.075f : 0.045f));
                    canvas.roundedRectangle(x, y, cw, ch, r);
                    continue;
                }
                const float amount = static_cast<float>(vel) / 127.0f;
                canvas.setColor(hba::ui::colour::withAlpha(colour, 0.16f));
                canvas.roundedRectangle(x, y, cw, ch, r);
                const float fh = std::max(px(3.0f), ch * amount);
                const bool now = live && v.step == s;
                canvas.setColor(now ? t.ink : hba::ui::colour::withAlpha(colour, 0.5f + 0.45f * amount));
                canvas.roundedRectangle(x, y + ch - fh, cw, fh, r);
            }
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (editing_) // a second button while one edits
            return;
        const int p = rowAt(e.position.y), s = stepAt(e.position.x);
        if (e.shouldTriggerPopup()) {
            if (p >= 0)
                rowMenu(p, e.position);
            return;
        }
        if (p < 0)
            return;
        if (s < 0) { // the row's name: select the pad and hear it
            ctx_.selectPad(p, false);
            ctx_.audition(p);
            return;
        }
        ctx_.model.beginPatternEdit();
        editing_ = true;
        button_ = e.button_id;
        row_ = p;
        step_ = s;
        pressY_ = e.position.y;
        moved_ = false;
        const auto vel = cell(p, s);
        wasOn_ = vel > 0;
        startVelocity_ = wasOn_ ? vel : kDefaultVelocity;
        if (!wasOn_)
            setCell(p, s, kDefaultVelocity);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!editing_)
            return;
        const int s = stepAt(e.position.x);
        if (s >= 0 && s != step_) { // along the row: the same way as the press
            moved_ = true;
            const auto lo = std::min(s, step_), hi = std::max(s, step_);
            for (int k = lo; k <= hi; ++k)
                setCell(row_, k, wasOn_ ? 0 : kDefaultVelocity);
            step_ = s;
            painting_ = true;
            return;
        }
        if (painting_)
            return;
        const float dy = pressY_ - e.position.y;
        if (std::abs(dy) > px(3.0f) || moved_) {
            moved_ = true;
            const int vel =
                std::clamp(static_cast<int>(std::lround(static_cast<float>(startVelocity_) + dy / px(1.2f))), 1, 127);
            setCell(row_, step_, static_cast<std::uint8_t>(vel));
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (!editing_ || (e.button_id != button_ && !e.isCancelled()))
            return;
        if (!e.isCancelled() && !moved_ && wasOn_)
            setCell(row_, step_, 0);
        ctx_.model.endPatternEdit();
        editing_ = false;
        painting_ = false;
    }

  private:
    float px(float v) const { return ctx_.px(v); }
    // The names' column, as wide as its widest name draws at this size: text keeps a floor (kMinTextPx) the layout does
    // not, so at the smallest sizes a column sized in design pixels would run the names into the grid.
    float nameX() const {
        return std::max(px(14.0f), std::ceil(textWidth(ctx_, "0", 9.5f, Weight::semibold) + px(5.0f)));
    }
    float labelW() const {
        float widest = 0.0f;
        for (const auto name : kPadNames)
            widest = std::max(widest, textWidth(ctx_, name, 10.5f));
        return std::max(px(kLabelW), std::ceil(nameX() + widest + std::max(5.0f, px(8.0f))));
    }
    float cellWidth() const { return (width() - labelW()) / static_cast<float>(kSteps); }
    float rowHeight() const { return (height() - px(kHeadH)) / static_cast<float>(kPadCount); }
    int rowAt(float y) const {
        const int r = static_cast<int>(std::floor((y - px(kHeadH)) / rowHeight()));
        return r >= 0 && r < kPadCount ? r : -1;
    }
    int stepAt(float x) const {
        if (x < labelW())
            return -1;
        const int s = static_cast<int>(std::floor((x - labelW()) / cellWidth()));
        return std::clamp(s, 0, kSteps - 1);
    }
    std::uint8_t cell(int p, int s) const {
        return ctx_.model.pattern().variations[static_cast<std::size_t>(ctx_.variation)][static_cast<std::size_t>(p)]
                                              [static_cast<std::size_t>(s)];
    }
    void setCell(int p, int s, std::uint8_t vel) {
        if (cell(p, s) == vel)
            return;
        Pattern next = ctx_.model.pattern();
        next.variations[static_cast<std::size_t>(ctx_.variation)][static_cast<std::size_t>(p)]
                       [static_cast<std::size_t>(s)] = vel;
        ctx_.model.setPattern(next);
    }

    void rowMenu(int p, visage::Point at) {
        enum { clear = 1, beats, eighths, offbeats };
        visage::PopupMenu menu;
        menu.addOption(clear, "Clear Row");
        menu.addOption(beats, "Every Beat");
        menu.addOption(eighths, "Every Eighth");
        menu.addOption(offbeats, "Off Beats");
        menu.onSelection() = [this, p](int item) {
            Pattern next = ctx_.model.pattern();
            auto& row = next.variations[static_cast<std::size_t>(ctx_.variation)][static_cast<std::size_t>(p)];
            for (int s = 0; s < kSteps; ++s) {
                bool on = false;
                if (item == beats)
                    on = s % 4 == 0;
                else if (item == eighths)
                    on = s % 2 == 0;
                else if (item == offbeats)
                    on = s % 4 == 2;
                row[static_cast<std::size_t>(s)] = on ? kDefaultVelocity : 0;
            }
            ctx_.model.beginPatternEdit();
            ctx_.model.setPattern(next);
            ctx_.model.endPatternEdit();
        };
        ctx_.showMenu(menu, *this, at);
    }

    std::uint64_t drawKey() const {
        const auto& m = ctx_.model;
        const auto& v = m.visuals();
        Key k;
        k(ctx_.variation)(ctx_.pad)(v.playing)(v.step)(v.variation)(width())(height())(ctx_.scale)(ctx_.displayScale());
        const auto& steps = m.pattern().variations[static_cast<std::size_t>(ctx_.variation)];
        for (const auto& row : steps)
            k.bytes(row.data(), row.size());
        for (int p = 0; p < kPadCount; ++p)
            k(m.padSound(p).family)(m.padSound(p).empty());
        return k.value();
    }

    Context& ctx_;
    std::uint64_t drawn_ = 0;
    bool editing_ = false, moved_ = false, painting_ = false, wasOn_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
    int row_ = -1, step_ = -1;
    float pressY_ = 0.0f;
    int startVelocity_ = kDefaultVelocity;
};

std::unique_ptr<Page> patternPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PATTERN",
                                       [&ctx] { return std::string("Pattern ") + (ctx.variation == 0 ? "A" : "B"); });
    Page& p = *page;
    p.setRole("Sixteen steps a pad, in two variations, and the kit's sound.");
    p.choices([] { return std::vector<std::string>{"A", "B"}; }, [&ctx] { return ctx.variation; },
              [&ctx](int i) { ctx.variation = std::clamp(i, 0, kVariations - 1); }, "EDIT", 11.5f, 14.0f);
    p.choices(
        [] {
            std::vector<std::string> v;
            for (const auto n : kChainNames)
                v.emplace_back(n);
            return v;
        },
        [&ctx] { return static_cast<int>(ctx.model.pattern().chain); },
        [&ctx](int i) {
            Pattern next = ctx.model.pattern();
            next.chain = static_cast<Chain>(i);
            ctx.model.beginPatternEdit();
            ctx.model.setPattern(next);
            ctx.model.endPatternEdit();
        },
        "PLAYS", 11.5f, 14.0f);
    p.toggle(ParamId::followHost, "Follow host");
    auto& grooves = p.own<hba::kit::TextButton>(ctx, "Grooves", [] {});
    grooves.setLook(hba::kit::TextButton::Look::framed);
    grooves.setMenu(true);
    grooves.setJustification(visage::Font::kLeft);
    grooves.setOnClick([&ctx, &grooves] {
        visage::PopupMenu menu;
        const auto& list = ctx.model.grooves();
        for (std::size_t i = 0; i < list.size(); ++i)
            menu.addOption(static_cast<int>(i) + 1, list[i].name);
        menu.addBreak();
        menu.addOption(1000, std::string("Clear ") + (ctx.variation == 0 ? "A" : "B"));
        menu.addOption(1001, "Copy A to B");
        menu.onSelection() = [&ctx](int item) {
            Pattern next = ctx.model.pattern();
            auto& shown = next.variations[static_cast<std::size_t>(ctx.variation)];
            const auto& list = ctx.model.grooves();
            if (item >= 1 && item <= static_cast<int>(list.size()))
                shown = list[static_cast<std::size_t>(item - 1)].steps;
            else if (item == 1000)
                shown = Variation{};
            else if (item == 1001)
                next.variations[1] = next.variations[0];
            else
                return;
            ctx.model.beginPatternEdit();
            ctx.model.setPattern(next);
            ctx.model.endPatternEdit();
        };
        ctx.showMenu(menu, grooves);
    });
    alsoLayout(p, [&p, &grooves] { grooves.setBounds(p.px(kLeftX), p.leftBottom(), p.px(120.0f), p.px(22.0f)); });

    auto& grid = p.own<PatternGrid>(ctx);
    p.place(grid, kCentreX, kPlotTop, kCentreW, kPlotH);
    p.valueAt(ParamId::swing, "SWING", 0, 0);
    // Following the host, the pattern plays at the host's tempo, which the transport reads; its own is out of play.
    auto& tempo = p.valueAt(ParamId::tempo, "TEMPO", 1, 0);
    const auto own = [&ctx] { return ctx.model.get(ParamId::followHost) < 0.5f; };
    tempo.setVisible(own());
    auto before = std::move(p.onTick);
    p.onTick = [before = std::move(before), own, &tempo] {
        const bool dirty = before && before();
        if (tempo.isVisible() == own())
            return dirty;
        tempo.setVisible(own());
        return true;
    };
    p.valueAt(ParamId::tune, "KIT TUNE", 0, 1);
    p.valueAt(ParamId::speed, "KIT SPEED", 1, 1);
    p.valueAt(ParamId::bodyLevel, "BODY", 0, 2);
    p.valueAt(ParamId::airLevel, "AIR", 1, 2);
    p.valueAt(ParamId::level, "OUTPUT", 0, 3);
    return page;
}

// ---- Motion

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  MOD " + std::to_string(mod + 1);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<hba::dsp::LaneMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == hba::dsp::LaneMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");
    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    alsoLayout(p, [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    });
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    hba::kit::addMatrix(*page, 110.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(browsePage(ctx));
        for (int tab = 0; tab < kPadTabCount; ++tab)
            for (int p = 0; p < kPadCount; ++p)
                addPage(padPage(ctx, p, static_cast<PadTab>(tab)));
        addPage(patternPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::browse:
            return 0;
        case Focus::pad:
            return static_cast<std::size_t>(kPadBase + static_cast<int>(context_.padTab) * kPadCount +
                                            std::clamp(context_.pad, 0, kPadCount - 1));
        case Focus::pattern:
            return kPatternPage;
        case Focus::motion:
            return static_cast<std::size_t>(kMotionBase + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
        default:
            return pageCount() - 1;
        }
    }
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace kd::ui
