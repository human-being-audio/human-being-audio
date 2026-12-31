// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/ui/touch_router.h>

namespace tl::ui {

// A clicked tile can regain focus when Live comes forward. Space must still start the transport.
class Tile : public hba::kit::Hotspot, public hba::ui::HasNoMenu {
  public:
    Tile(Context& ctx, std::function<std::string()> name, std::function<void()> press)
        : Hotspot(ctx, std::move(name), std::move(press)), ctx_(ctx) {
        setIgnoresMouseEvents(false, false);
    }
    ~Tile() override {
        if (ctx_.pointerTile == this)
            ctx_.pointerTile = nullptr;
    }
    void focusChanged(bool focused, bool clicked) override {
        Hotspot::focusChanged(focused, clicked);
        if (focused && (clicked || hba::ui::FocusVisibility::pressing))
            ctx_.pointerTile = this;
        else if (focused && hba::ui::FocusVisibility::tabbing)
            ctx_.pointerTile = nullptr;
    }
    bool keyPress(const visage::KeyEvent& key) override {
        using K = visage::KeyCode;
        const auto code = key.keyCode();
        if (ctx_.pointerTile == this && (code == K::Space || code == K::Return))
            return false;
        if (!key.isMainModifier() && (code == K::Left || code == K::Right || code == K::Up || code == K::Down))
            ctx_.pointerTile = nullptr;
        return Hotspot::keyPress(key);
    }

  protected:
    Context& ctx_;
};

class SourceTile : public Tile {
  public:
    SourceTile(Context& ctx, std::function<int()> source, std::function<std::string()> name,
               std::function<void()> press)
        : Tile(ctx, std::move(name), std::move(press)), source_(std::move(source)) {}
    ~SourceTile() override {
        if (carrying_)
            hba::kit::carryCancel(ctx_);
    }
    void mouseEnter(const visage::MouseEvent&) override {
        hover_ = true;
        ctx_.hoverSource = source_();
        setCursorStyle(visage::MouseCursor::Pointing);
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = false;
        if (!carrying_)
            clearHover();
        redraw();
    }
    void mouseDown(const visage::MouseEvent& e) override {
        if (pressed_ || !e.isLeftButton() || e.shouldTriggerPopup())
            return;
        focusChanged(true, true);
        press_.hold(e);
        down_ = e.position;
        pressed_ = true;
    }
    void mouseDrag(const visage::MouseEvent& e) override {
        if (!pressed_)
            return;
        if (!carrying_) {
            const float slop = ctx_.touch ? hba::ui::TouchRouter::kSlop : ctx_.px(5);
            if (std::hypot(e.position.x - down_.x, e.position.y - down_.y) < slop)
                return;
            ctx_.finishLinkDepth();
            carrying_ = hba::kit::carryStart(ctx_, source_(), positionInWindow() + down_);
        }
        if (carrying_)
            hba::kit::carryMove(ctx_, positionInWindow() + e.position);
    }
    void mouseUp(const visage::MouseEvent& e) override {
        if (!pressed_ || (!e.isCancelled() && e.button_id != visage::kMouseButtonLeft))
            return;
        pressed_ = false;
        const auto tap = press_.lift(*this, e);
        if (carrying_) {
            carrying_ = false;
            const int source = ctx_.dragSource;
            const auto* target = ctx_.landingTarget();
            const int dest = target ? target->param : -1;
            if (e.isCancelled())
                hba::kit::carryCancel(ctx_);
            else if (hba::kit::carryDrop(ctx_))
                ctx_.selectLink(source, ctx_.model.findRoute(source, dest));
            if (!hover_)
                clearHover();
        } else if (tap)
            activate();
    }

  protected:
    bool hover_ = false;

  private:
    void clearHover() {
        if (ctx_.hoverSource == source_())
            ctx_.hoverSource = hba::kit::kNoSource;
    }
    std::function<int()> source_;
    bool pressed_ = false, carrying_ = false;
    visage::Point down_{};
    hba::kit::LiftedPress press_;
};

} // namespace tl::ui
