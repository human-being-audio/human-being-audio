// SPDX-License-Identifier: GPL-3.0-or-later
// The menu every editor opens (hba::kit::Context::showMenu). A mouse plays it as Visage's own. For fingers its rows
// are as tall as a finger needs, and TouchRouter plays it, one finger at a time: an option is picked as the finger
// lifts from it, a finger that moves scrolls a list longer than the window, and one that lands outside closes the menu
// and presses nothing.
#pragma once

#include <visage/ui.h>

#include <vector>

namespace hba::ui {

class Menu final : public visage::PopupMenuFrame {
  public:
    // The least height of a row a finger picks (TouchRouter::kTarget).
    static constexpr float kFingerRow = 44.0f;

    // Opens over the anchor's window at a point on the anchor; without one, under the anchor.
    static void show(const visage::PopupMenu& menu, visage::Frame& anchor, bool fingers,
                     visage::Point at = {visage::PopupMenu::kNotSet, visage::PopupMenu::kNotSet});
    // The menu open over this top-level frame, or null. A menu that is closing is not open.
    static Menu* over(const visage::Frame& root);

    Menu(const visage::PopupMenu& menu, bool fingers) : visage::PopupMenuFrame(menu), fingers_(fingers) {}

    bool isOpen() const { return !closing_ && isVisible(); }
    // The lists showing: the menu's own, then the submenu open from it.
    std::vector<visage::PopupList*> lists() const;

    // What a finger does, at points in the window.
    visage::PopupList* listAt(visage::Point at) const;
    void highlight(visage::Point at); // the row at the point; elsewhere, none
    void highlightNone();
    void pick(visage::Point at); // an option closes the menu; a submenu's row opens it
    static bool scrolls(const visage::PopupList& list) { return list.renderHeight() > list.height() + 0.5f; }
    static void scroll(visage::PopupList& list, float down);
    void dismiss();

    void optionSelected(const visage::PopupMenu& option, visage::PopupList* list) override;
    void subMenuSelected(const visage::PopupMenu& option, int y, visage::PopupList* list) override;
    void focusChanged(bool focused, bool clicked) override;

  private:
    void close();

    const bool fingers_;
    bool closing_ = false;
};

} // namespace hba::ui
