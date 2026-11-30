// SPDX-License-Identifier: AGPL-3.0-or-later
// The bottom line: eight assignable macros and what the voice engine is doing. A macro is a
// host-automatable control whose only job is to move whatever it is routed to. Drag its number onto
// any control to give it a target; drag the rest of the cell to set it; right-click for its routes.
#include "mod.h"
#include "panels.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vl::ui {

namespace {

ModSource macroSource(int k) { return static_cast<ModSource>(static_cast<int>(ModSource::macro1) + k); }

class MacroSlot final : public ParamFrame {
  public:
    MacroSlot(Context& ctx, int k) : ParamFrame(ctx, macroParam(macroSource(k)), colour::ink), k_(k) {
        setName("Macro " + std::to_string(k + 1));
    }
    ~MacroSlot() override {
        if (carrying_)
            carryCancel(context_);
        if (held_) // the editor closed mid-drag: the host's gesture still has to end
            context_.model.end(id());
        if (context_.hoverSource == source())
            context_.hoverSource = ModSource::off;
    }

    void tick() override {
        shown_.target = normalised();
        if (!primed_) {
            shown_.snap(shown_.target);
            primed_ = true;
            redraw();
        }
        hover_.target = active() || carrying_ ? 1.0f : 0.0f;
        bool moving = shown_.step(context_.dt, 0.24f, 0.9f);
        moving = hover_.step(context_.dt, 0.05f) || moving;
        // What it moves, the control under the pointer, a carry: all change the picture.
        float key = static_cast<float>(context_.hoverParam) * 3.0f +
                    (context_.selectedSource == source() ? 0.5f : 0.0f) +
                    (context_.dragSource == source() ? 0.25f : 0.0f);
        for (int i = 0; i < kModSlotCount; ++i) {
            const ModSlot slot = context_.model.modSlot(i);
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
            context_.hoverSource = ModSource::off;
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
            carrying_ = true;
            carryStart(context_, source(), positionInWindow() + visage::Point(handleX(), height() * 0.5f));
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
        } else if (!e.isCancelled()) {
            context_.selectedSource = source();
        }
        redraw();
    }

  private:
    ModSource source() const { return macroSource(k_); }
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
        std::vector<ModSlot> routes;
        for (int i = 0; i < kModSlotCount; ++i) {
            const ModSlot slot = ctx.model.modSlot(i);
            if (slot.source == source())
                routes.push_back(slot);
        }
        const bool points =
            ctx.hoverParam >= 0 && sourceMoves(ctx.model, source(), static_cast<ParamId>(ctx.hoverParam));
        const bool picked = ctx.selectedSource == source();

        // The number is the handle: a small disc, lit while carried or when the control under the
        // pointer is one it moves.
        const float r = ctx.px(6.5f), cx = handleX(), cy = ctx.px(8.0f);
        const bool lit = carrying_ || points;
        canvas.setColor(lit ? colour::accent : colour::inkA(routes.empty() ? 0.1f + 0.1f * hov : 0.16f + 0.1f * hov));
        canvas.circle(cx - r, cy - r, 2.0f * r);
        if (picked && !lit) {
            canvas.setColor(colour::accentA(0.9f));
            canvas.ring(cx - r, cy - r, 2.0f * r, std::max(1.0f, ctx.px(1.1f)));
        }
        vl::ui::text(canvas, ctx, std::to_string(k_ + 1), cx - r, cy - r, 2.0f * r, 2.0f * r, 9.0f,
                     lit ? 1.0f : (routes.empty() ? 0.5f : 0.9f), Weight::medium, visage::Font::kCenter,
                     lit ? colour::bg : colour::ink);

        // Its own name if it has one, else what it moves.
        std::string label = "MACRO " + std::to_string(k_ + 1);
        if (const std::string named = ctx.model.macroName(k_); !named.empty()) {
            label = named;
        } else if (!routes.empty()) {
            label = std::string(modDestName(routes.front().dest));
            if (routes.size() > 1)
                label += " +" + std::to_string(routes.size() - 1);
        }
        caps(canvas, ctx, label, ctx.px(18.0f), ctx.px(2.5f), ctx.px(13.0f),
             routes.empty() ? lerp(0.32f, 0.6f, hov) : lerp(0.6f, 0.95f, hov), 8.0f);
        char value[8];
        std::snprintf(value, sizeof value, "%d", static_cast<int>(std::lround(this->value() * 100.0f)));
        vl::ui::text(canvas, ctx, value, 0.0f, 0.0f, w, ctx.px(16.0f), 10.5f, routes.empty() ? 0.5f : 0.95f,
                     Weight::regular, visage::Font::kRight);

        const float y = ctx.px(22.0f), line = std::max(1.0f, ctx.px(1.0f));
        canvas.setColor(colour::inkA(0.16f + 0.1f * hov));
        canvas.rectangle(0.0f, y, w, line);
        canvas.setColor(colour::inkA(routes.empty() ? 0.45f : 0.95f));
        canvas.rectangle(0.0f, y - ctx.px(0.5f), w * std::clamp(shown_.value, 0.0f, 1.0f), ctx.px(2.0f));
        // One tick per target under the bar.
        for (std::size_t i = 0; i < std::min<std::size_t>(routes.size(), 12); ++i) {
            canvas.setColor(colour::inkA(0.45f));
            canvas.rectangle(static_cast<float>(i) * ctx.px(5.0f), y + ctx.px(4.0f), ctx.px(3.0f), line);
        }
    }

    int k_;
    Spring shown_;
    Smooth hover_;
    float key_ = -1.0f, downX_ = 0.0f, downY_ = 0.0f;
    std::string drawnName_;
    bool primed_ = false, carrying_ = false, onHandleDown_ = false, held_ = false;
    visage::MouseButton button_ = visage::kMouseButtonNone;
};

class MacroBar final : public Panel {
  public:
    explicit MacroBar(Context& ctx) : Panel(ctx) {
        for (int k = 0; k < kMacroCount; ++k)
            slots_.push_back(&add<MacroSlot>(ctx, k));
    }

    void resized() override {
        for (std::size_t i = 0; i < slots_.size(); ++i)
            slots_[i]->setBounds(px(60.0f + 124.0f * static_cast<float>(i)), px(14.0f), px(108.0f), px(30.0f));
    }

    void tick() override {
        const auto& tel = context_.model.visuals();
        const float key = static_cast<float>(tel.activeNote) * 31.0f + static_cast<float>(tel.activeVoices) +
                          context_.model.get(ParamId::playMode) * 7.0f + context_.model.get(ParamId::quality) * 3.0f;
        if (key != key_) {
            key_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(colour::bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, colour::inkA(0.07f));
        const auto& tel = context_.model.visuals();
        static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const auto choice = [this](ParamId id) {
            const auto& s = spec(id);
            const auto idx = static_cast<std::size_t>(std::clamp(static_cast<int>(std::lround(context_.model.get(id))),
                                                                 0, static_cast<int>(s.choices.size()) - 1));
            return std::string(s.choices[idx]);
        };
        std::string line;
        if (tel.activeNote >= 0)
            line = std::string(kNames[tel.activeNote % 12]) + std::to_string(tel.activeNote / 12 - 1) + "     ";
        line += choice(ParamId::playMode) + "     " + std::to_string(std::max(0, tel.activeVoices)) + " / 16     " +
                choice(ParamId::quality) + " OS";
        text(canvas, context_, line, width() - px(44.0f) - px(260.0f), px(13.0f), px(260.0f), px(18.0f), 11.0f, 0.5f,
             Weight::regular, visage::Font::kRight);
    }

  private:
    std::vector<MacroSlot*> slots_;
    float key_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeMacroBar(Context& context) { return std::make_unique<MacroBar>(context); }

} // namespace vl::ui
