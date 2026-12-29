// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "theme.h"

#include <hba/kit/hotspot.h>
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

} // namespace tl::ui
