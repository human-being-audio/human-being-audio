// SPDX-License-Identifier: GPL-3.0-or-later
// A place on a drawn surface (a station, a lane, a tab, a corner) that the keyboard and a screen reader can reach:
// a frame over it that leaves the pointer to the surface beneath, named for what it does (hba::host::AccessibleControls
// reads the name and presses it as an hba::ui::ActionControl), pressed with Return or Space, the studio's hairline
// round it while the keyboard has it. Hotspots in a row step with the arrow keys.
#pragma once

#include <hba/kit/context.h>
#include <hba/ui/accessible_controls.h>
#include <hba/ui/controls.h>

#include <visage/ui.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace hba::kit {

class Hotspot : public visage::Frame, public hba::ui::ActionControl {
  public:
    Hotspot(Context& ctx, std::function<std::string()> name, std::function<void()> press)
        : ctx_(ctx), name_(std::move(name)), press_(std::move(press)) {
        setIgnoresMouseEvents(true, false);
        setAcceptsKeystrokes(true);
        sync();
    }

    // The row it steps along with Left and Right (or Up and Down).
    void setRow(std::vector<Hotspot*>* row) { row_ = row; }

    // Its name as what it does now says ("Cut, held", "Drone, on"): called as the surface ticks.
    void sync() {
        std::string n = name_();
        if (n != name())
            setName(std::move(n));
    }

    void activate() override {
        if (press_)
            press_();
        sync();
    }

    bool keyPress(const visage::KeyEvent& key) override {
        if (key.isMainModifier())
            return false;
        const auto code = key.keyCode();
        if (code == visage::KeyCode::Return || code == visage::KeyCode::Space) {
            focusCue_.keyboardUsed();
            if (!key.isRepeat())
                activate();
            return true;
        }
        if (row_ != nullptr) {
            const int step = code == visage::KeyCode::Right || code == visage::KeyCode::Down ? 1
                             : code == visage::KeyCode::Left || code == visage::KeyCode::Up  ? -1
                                                                                             : 0;
            if (step != 0) {
                const auto& row = *row_;
                for (std::size_t i = 0; i < row.size(); ++i)
                    if (row[i] == this) {
                        const auto next = static_cast<std::size_t>(
                            (static_cast<int>(i) + step + static_cast<int>(row.size())) % static_cast<int>(row.size()));
                        row[next]->focusCue_.keyboardUsed();
                        row[next]->requestKeyboardFocus();
                        return true;
                    }
            }
        }
        return false; // every other key is the host's
    }

    void focusChanged(bool focused, bool clicked) override {
        focusCue_.changed(focused, clicked);
        redraw();
    }

    void draw(visage::Canvas& canvas) override {
        if (focusCue_.visible)
            hba::ui::drawKeyboardFocus(canvas, *this, ctx_.scale);
    }

  private:
    Context& ctx_;
    std::function<std::string()> name_;
    std::function<void()> press_;
    std::vector<Hotspot*>* row_ = nullptr;
    hba::ui::FocusVisibility focusCue_;
};

// One in a row beside a surface the player presses or drags, which keeps its edge from a finger.
class RowHotspot final : public Hotspot, public hba::ui::KeepsToRow {
  public:
    using Hotspot::Hotspot;
};

// A bar a finger drags on a surface whose other places it taps right beside it.
class BarHotspot final : public Hotspot, public hba::ui::KeepsToSquare, public hba::ui::HasNoMenu {
  public:
    using Hotspot::Hotspot;
};

} // namespace hba::kit
