// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/core/midi_learn.h>
#include <hba/kit/controls.h>
#include <hba/kit/learn.h>
#include <hba/kit/macros.h>
#include <hba/kit/mod.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace hba::kit {

namespace {

// A macro's own name if it has one, else what it moves.
std::string macroLabel(const Context& ctx, int k) {
    if (std::string named = ctx.model.macroName(k); !named.empty())
        return named;
    const int source = ctx.model.macroSource(k);
    std::string first;
    int count = 0;
    for (int i = 0; i < ctx.model.routeSlots(); ++i)
        if (const Route slot = ctx.model.route(i); slot.source == source && count++ == 0)
            first = ctx.model.destName(slot.dest);
    if (count == 0)
        return "MACRO " + std::to_string(k + 1);
    return count > 1 ? first + " +" + std::to_string(count - 1) : first;
}

class MacroSlot final : public ParamFrame {
  public:
    MacroSlot(Context& ctx, int k, MacroLook look) : ParamFrame(ctx, ctx.model.macroParam(k)), k_(k), look_(look) {
        setName("Macro " + std::to_string(k + 1));
    }
    ~MacroSlot() override {
        if (carrying_)
            carryCancel(context_);
        if (context_.hoverSource == source())
            context_.hoverSource = kNoSource;
    }

    void tick() override {
        shown_.target = normalised();
        presence_.target = context_.model.macroInPlay(k_) || active() || carrying_ ? 1.0f : kOutOfPlay;
        if (!primed_) {
            shown_.snap(shown_.target);
            presence_.value = presence_.target;
            setAlphaTransparency(presence_.value);
            primed_ = true;
            redraw();
        }
        hover_.target = active() || carrying_ ? 1.0f : 0.0f;
        bool moving = shown_.step(context_.dt, 0.24f, 0.9f);
        moving = hover_.step(context_.dt, 0.05f) || moving;
        if (presence_.step(context_.dt, 0.07f)) {
            setAlphaTransparency(presence_.value > 0.996f ? 1.0f : presence_.value);
            moving = true;
        }
        if (const auto* table = context_.model.midiLearn(); k_ == 0 && table) {
            const float wheel = table->macroWheel();
            const bool assigned = table->wheelOnMacro();
            moving = moving || wheel_ != wheel || assigned != wheelAssigned_;
            wheel_ = wheel;
            wheelAssigned_ = assigned;
        }
        // What it moves, the control under the pointer, a carry: all change the picture.
        float key = static_cast<float>(context_.hoverParam) * 3.0f +
                    (context_.selectedSource == source() ? 0.5f : 0.0f) +
                    (context_.dragSource == source() ? 0.25f : 0.0f);
        for (int i = 0; i < context_.model.routeSlots(); ++i) {
            const Route slot = context_.model.route(i);
            if (slot.source == source())
                key += static_cast<float>(i + 1) * 13.0f + static_cast<float>(slot.dest) * 3.0f + slot.amount * 31.0f;
        }
        if (const std::string named = context_.model.macroName(k_); named != drawnName_) {
            drawnName_ = named;
            moving = true;
        }
        if (key != key_) {
            key_ = key;
            moving = true;
        }
        if (moving)
            redraw();
        ParamFrame::tick();
    }

    void mouseEnter(const visage::MouseEvent& e) override {
        ParamFrame::mouseEnter(e);
        context_.hoverSource = source(); // the controls it moves light up
    }

    void mouseExit(const visage::MouseEvent& e) override {
        ParamFrame::mouseExit(e);
        if (!carrying_ && context_.hoverSource == source())
            context_.hoverSource = kNoSource;
        setCursorStyle(visage::MouseCursor::Arrow);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        setCursorStyle(onHandle(e.position.x) ? visage::MouseCursor::Pointing : visage::MouseCursor::VerticalResize);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (carrying_ || onHandleDown_ || held_)
            return; // a second button mid-gesture
        if (e.shouldTriggerPopup()) {
            showMacroMenu(context_, *this, source(), e.position, [this] { rename(); });
            return;
        }
        if (e.repeatClickCount() >= 2 && onLabel(e.position.x)) { // double-click the name to rename
            rename();
            return;
        }
        button_ = e.button_id;
        if (onHandle(e.position.x)) { // the number: carry the macro to a control, or pick it for Alt-drag
            onHandleDown_ = true;
            downX_ = e.position.x;
            downY_ = e.position.y;
            return;
        }
        context_.settle(id());
        held_ = e.repeatClickCount() < 2; // a double-click resets in one step and holds nothing
        ParamFrame::mouseDown(e);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (!onHandleDown_) {
            ParamFrame::mouseDrag(e);
            return;
        }
        if (!carrying_) {
            if (std::hypot(e.position.x - downX_, e.position.y - downY_) < context_.px(5.0f))
                return;
            carrying_ = carryStart(context_, source(), positionInWindow() + visage::Point(handleX(), height() * 0.5f));
            if (!carrying_)
                return;
        }
        carryMove(context_, positionInWindow() + e.position);
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (e.button_id != button_ && !e.isCancelled())
            return; // only the button that started a gesture ends it
        if (!onHandleDown_) {
            held_ = false;
            ParamFrame::mouseUp(e);
            return;
        }
        onHandleDown_ = false;
        if (carrying_) {
            carrying_ = false;
            if (e.isCancelled())
                carryCancel(context_);
            else
                carryDrop(context_);
            if (!active() && context_.hoverSource == source())
                context_.hoverSource = kNoSource;
        } else if (!e.isCancelled()) {
            context_.selectedSource = source();
        }
        redraw();
    }

  private:
    int source() const { return context_.model.macroSource(k_); }
    bool onLabel(float x) const { return x >= context_.px(16.0f) && x < width() - context_.px(30.0f); }

    void rename() {
        if (!context_.editText)
            return;
        context_.editText(*this, context_.px(12.0f), -context_.px(3.0f), width() - context_.px(10.0f),
                          context_.px(22.0f), context_.model.macroName(k_), 11.5f, [this](const std::string& typed) {
                              // At most 24 characters, cut between characters, not inside one.
                              std::string name;
                              int count = 0;
                              for (std::size_t i = 0; i < typed.size(); ++i) {
                                  const auto c = static_cast<unsigned char>(typed[i]);
                                  if ((c & 0xC0u) != 0x80u && ++count > 24)
                                      break;
                                  name.push_back(typed[i]);
                              }
                              context_.model.setMacroName(k_, name);
                              redraw();
                          });
    }
    float handleX() const { return context_.px(7.0f); }
    bool onHandle(float x) const { return x < context_.px(16.0f); }

    void paint(visage::Canvas& canvas) override {
        const auto& ctx = context_;
        const float w = width(), hov = hover_.value;
        const Theme& t = ctx.theme;
        std::vector<Route> routes;
        for (int i = 0; i < ctx.model.routeSlots(); ++i) {
            const Route slot = ctx.model.route(i);
            if (slot.source == source())
                routes.push_back(slot);
        }
        const bool points = ctx.hoverParam >= 0 && ctx.model.sourceMoves(source(), ctx.hoverParam);
        const bool picked = ctx.selectedSource == source();

        // The number is the handle: a small disc, lit while carried or when the control under the
        // pointer is one it moves.
        const float r = ctx.px(6.5f), cx = handleX(), cy = ctx.px(8.0f);
        const bool lit = carrying_ || points;
        canvas.setColor(lit ? t.accent : t.inkA(routes.empty() ? 0.1f + 0.1f * hov : 0.16f + 0.1f * hov));
        canvas.circle(cx - r, cy - r, 2.0f * r);
        if (picked && !lit) {
            canvas.setColor(t.accentA(0.9f));
            canvas.ring(cx - r, cy - r, 2.0f * r, std::max(1.0f, ctx.px(1.1f)));
        }
        hba::kit::text(canvas, ctx, std::to_string(k_ + 1), cx - r, cy - r, 2.0f * r, 2.0f * r, 9.0f,
                       lit ? 1.0f : (routes.empty() ? 0.5f : 0.9f), Weight::medium, visage::Font::kCenter,
                       lit ? t.bg : t.ink);

        const std::string label = macroLabel(ctx, k_);
        const float labelAlpha = routes.empty() ? lerp(0.32f, 0.6f, hov) : lerp(0.6f, 0.95f, hov);
        const float valueAlpha = routes.empty() ? 0.5f : 0.95f;
        if (look_ == MacroLook::counted) {
            caps(canvas, ctx, label, ctx.px(18.0f), ctx.px(2.5f), ctx.px(13.0f), labelAlpha, 8.0f);
            char value[8];
            std::snprintf(value, sizeof value, "%d", static_cast<int>(std::lround(this->value() * 100.0f)));
            hba::kit::text(canvas, ctx, value, 0.0f, 0.0f, w, ctx.px(16.0f), 10.5f, valueAlpha, Weight::regular,
                           visage::Font::kRight);
        } else {
            const std::string value = ctx.model.format(id(), this->value());
            const float labelX = ctx.px(18.0f), gap = ctx.px(6.0f);
            const float room = w - labelX - textWidth(ctx, value, 10.5f) - gap;
            bool valued = active() || carrying_;
            if (!valued) {
                const float widest = w - labelX - textWidth(ctx, ctx.model.format(id(), 1.0f), 10.5f) - gap;
                valued = true;
                for (int k = 0; k < ctx.model.macroCount() && valued; ++k)
                    valued = capsWidth(ctx, macroLabel(ctx, k), 8.0f) <= widest;
            }
            caps(canvas, ctx, valued ? fitCaps(ctx, label, room, 8.0f) : label, labelX, ctx.px(2.5f), ctx.px(13.0f),
                 labelAlpha, 8.0f);
            if (valued)
                hba::kit::text(canvas, ctx, value, 0.0f, 0.0f, w, ctx.px(16.0f), 10.5f, valueAlpha, Weight::regular,
                               visage::Font::kRight);
        }

        const float y = ctx.px(22.0f), line = std::max(1.0f, ctx.px(1.0f));
        canvas.setColor(t.inkA(0.16f + 0.1f * hov));
        canvas.rectangle(0.0f, y, w, line);
        canvas.setColor(t.inkA(routes.empty() ? 0.45f : 0.95f));
        const float base = w * std::clamp(shown_.value, 0.0f, 1.0f);
        canvas.rectangle(0.0f, y - ctx.px(0.5f), base, ctx.px(2.0f));
        if (wheel_ > 0.0f) {
            canvas.setColor(t.accent);
            canvas.rectangle(base, y - ctx.px(0.5f), (w - base) * wheel_, ctx.px(2.0f));
        }
        if (look_ == MacroLook::counted) {
            for (std::size_t i = 0; i < std::min<std::size_t>(routes.size(), 12); ++i) {
                canvas.setColor(t.inkA(0.45f));
                canvas.rectangle(static_cast<float>(i) * ctx.px(5.0f), y + ctx.px(4.0f), ctx.px(3.0f), line);
            }
        }
        // The controller that moves it, at the other end of the row.
        drawLearnMark(canvas, ctx, id(), 0.0f, y + ctx.px(1.0f), ctx.px(7.0f), visage::Font::kRight, w);
    }

    int k_;
    MacroLook look_;
    Spring shown_;
    Smooth hover_, presence_;
    float wheel_ = 0.0f;
    bool wheelAssigned_ = false;
    float key_ = -1.0f, downX_ = 0.0f, downY_ = 0.0f;
    std::string drawnName_;
    bool primed_ = false, carrying_ = false, onHandleDown_ = false, held_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

class MacroBar final : public Panel {
    static constexpr float kSlotPitch = 118.0f;

  public:
    MacroBar(Context& ctx, MacroBarStatus status, MacroLook look) : Panel(ctx), status_(std::move(status)) {
        for (int k = 0; k < ctx.model.macroCount(); ++k)
            slots_.push_back(&add<MacroSlot>(ctx, k, look));
    }

    void resized() override {
        if (context_.narrow) {
            const float margin = px(kNarrowMargin), gap = px(kNarrowGap), pitch = rowPitch();
            const float w = (width() - 2.0f * margin - static_cast<float>(kNarrowPerRow - 1) * gap) /
                            static_cast<float>(kNarrowPerRow);
            for (std::size_t i = 0; i < slots_.size(); ++i) {
                const auto row = static_cast<float>(i / kNarrowPerRow), column = static_cast<float>(i % kNarrowPerRow);
                slots_[i]->setBounds(margin + column * (w + gap), (row + 0.5f) * pitch - px(15.0f), w, px(30.0f));
            }
            return;
        }
        for (std::size_t i = 0; i < slots_.size(); ++i)
            slots_[i]->setBounds(px(60.0f + kSlotPitch * static_cast<float>(i)), px(14.0f), px(104.0f), px(30.0f));
    }

    // Four to a row, a finger apart, and the voicing summed up on a row of its own under them.
    Span narrowHeight(float) const override {
        const float least = narrowRows() * std::max(42.0f, (hba::ui::TouchRouter::kSquare + 1.0f) / context_.scale);
        return {least, 1.3f * least};
    }

    void tick() override {
        const float key = (status_.key ? status_.key() : 0.0f) + (hot_ ? 0.5f : 0.0f);
        if (key != key_) {
            key_ = key;
            redraw();
        }
    }

    // The voicing, summed up at the right end, in the same place in every product: click it for the page
    // that holds it.
    void draw(visage::Canvas& canvas) override {
        const Theme& t = context_.theme;
        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        if (!context_.narrow) // there it stands among a page's leaves
            hline(canvas, 0.0f, 0.5f, width(), 1.0f, t.inkA(0.07f));
        if (!status_.text)
            return;
        // It has the room after the last macro (a row of its own in a narrow window); a line too long for it loses
        // words from the front.
        std::string line = status_.text();
        const float right = width() - px(context_.narrow ? kNarrowMargin : 44.0f);
        const float room = context_.narrow ? right - px(kNarrowMargin)
                                           : right - px(60.0f + kSlotPitch * static_cast<float>(slots_.size()) + 4.0f);
        const float top = context_.narrow ? statusTop() : px(13.0f);
        while (!line.empty() && textWidth(context_, line, 11.0f) > room) {
            // Drop the first part: up to the next gap, then the separator there (spaces and a middle dot).
            auto next = line.find("  ");
            const auto skipSpaces = [&line](std::size_t at) {
                return at == std::string::npos ? at : line.find_first_not_of(' ', at);
            };
            next = skipSpaces(next);
            if (next != std::string::npos && line.compare(next, 2, "\xc2\xb7") == 0)
                next = skipSpaces(next + 2);
            line = next == std::string::npos ? std::string() : line.substr(next);
        }
        const float w = textWidth(context_, line, 11.0f), x = right - w;
        text(canvas, context_, line, right - room, top, room, px(18.0f), 11.0f, hot_ ? 0.95f : 0.55f, Weight::regular,
             visage::Font::kRight);
        if (context_.openVoicing)
            hline(canvas, x, top + px(20.0f), w, std::max(1.0f, px(0.8f)), t.inkA(hot_ ? 0.6f : 0.12f));
        statusX_ = x;
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const bool hot = context_.openVoicing && onStatus(e.position);
        if (hot != hot_) {
            hot_ = hot;
            setCursorStyle(hot ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hot_ = false;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (context_.openVoicing && onStatus(e.position) && !e.shouldTriggerPopup())
            context_.openVoicing();
    }

  private:
    static constexpr std::size_t kNarrowPerRow = 4;
    static constexpr float kNarrowMargin = 14.0f, kNarrowGap = 10.0f;
    // In a narrow window the bar's height is shared among its rows, the voicing's the last.
    float narrowRows() const {
        return static_cast<float>((slots_.size() + kNarrowPerRow - 1) / kNarrowPerRow + (status_.text ? 1 : 0));
    }
    float rowPitch() const { return height() / narrowRows(); }
    float statusTop() const { return height() - 0.5f * rowPitch() - px(9.0f); }
    bool onStatus(visage::Point at) const {
        if (context_.narrow)
            return at.y >= height() - rowPitch() && at.x >= std::min(statusX_, width() - px(140.0f)) - px(6.0f);
        return at.x >= std::min(statusX_, width() - px(140.0f)) - px(6.0f) && at.x <= width() - px(40.0f);
    }

    MacroBarStatus status_;
    std::vector<MacroSlot*> slots_;
    float key_ = -1.0f, statusX_ = 1.0e9f;
    bool hot_ = false;
};

} // namespace

std::unique_ptr<Panel> makeMacroBar(Context& context, MacroBarStatus status, MacroLook look) {
    return std::make_unique<MacroBar>(context, std::move(status), look);
}

} // namespace hba::kit
